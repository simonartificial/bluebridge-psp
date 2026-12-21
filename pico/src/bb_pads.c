#include "bb_pads.h"

#include <stdio.h>
#include <string.h>

#include <btstack.h>
#include <btstack_tlv.h>
#include <pico/critical_section.h>
#include <pico/time.h>

#include "bb_platform.h"

#define TICK_MS 100
// After a change, look at the pairings at once and again a bit later: some are
// only stored after the controller is ready. Not all the time, because reading
// them all takes a while.
#define REFRESH_AGAIN_TICKS 30
#define BATTERY_TICKS 20

typedef struct {
    uint8_t addr[6];
    uint8_t type;   // BB_PAD_CLASSIC or BB_PAD_LE + address type
    uint8_t flags;  // BB_PAD_CONNECTED, BB_PAD_IN_USE
    uint8_t battery;  // percent, 0 = not known
    char name[BB_PAD_NAME];
} pad_t;

// BTstack stores pairings without names, so the names are stored here, in
// the same flash area.
#define NAME_TAG(i) (0x42424E00u + (uint32_t)(i))  // "BBN", slot
typedef struct {
    uint8_t addr[6];
    uint8_t type;
    char name[BB_PAD_NAME];
} name_t;

// Shared by the cores, guarded by g_lock.
static critical_section_t g_lock;
static pad_t g_pads[BB_MAX_PADS];
static uint8_t g_count, g_list_id, g_done_id;
static bb_command_packet g_command;  // to carry out, id 0 = none
static uint8_t g_drops, g_drop_reason, g_drop_battery;
static uint32_t g_drop_ms;

static uint8_t g_next;  // core 1 only

// Core 0 only.
static btstack_timer_source_t g_timer;
static name_t g_names[BB_MAX_PADS];  // copy of what is in flash
static bool g_dirty = true;
static int g_again_ticks;
static int g_battery_ticks;

void bb_pads_init(void) {
    critical_section_init(&g_lock);
}

// ---- Names ------------------------------------------------------------------

static bool same_pad(const uint8_t* addr_a, uint8_t type_a, const uint8_t* addr_b, uint8_t type_b) {
    return type_a == type_b && memcmp(addr_a, addr_b, 6) == 0;
}

static void load_names(void) {
    const btstack_tlv_t* tlv;
    void* context;
    btstack_tlv_get_instance(&tlv, &context);
    for (int i = 0; tlv != NULL && i < BB_MAX_PADS; i++) {
        if (tlv->get_tag(context, NAME_TAG(i), (uint8_t*)&g_names[i], sizeof(name_t)) != sizeof(name_t))
            memset(&g_names[i], 0, sizeof(name_t));
        g_names[i].name[BB_PAD_NAME - 1] = 0;
    }
}

static void write_name(int slot) {
    const btstack_tlv_t* tlv;
    void* context;
    btstack_tlv_get_instance(&tlv, &context);
    if (tlv == NULL)
        return;
    if (g_names[slot].name[0] != 0)
        tlv->store_tag(context, NAME_TAG(slot), (const uint8_t*)&g_names[slot], sizeof(name_t));
    else
        tlv->delete_tag(context, NAME_TAG(slot));
}

static int find_name(const uint8_t* addr, uint8_t type) {
    for (int i = 0; i < BB_MAX_PADS; i++) {
        if (g_names[i].name[0] != 0 && same_pad(g_names[i].addr, g_names[i].type, addr, type))
            return i;
    }
    return -1;
}

// The name to show. Sony calls most of its pads "Wireless Controller", and
// a controller that reconnects by itself may not have sent a name.
static const char* pad_name(const uni_hid_device_t* d) {
    if (d->vendor_id == 0x054c) {
        switch (d->product_id) {
            case 0x0268: return "DualShock 3";
            case 0x05c4:
            case 0x09cc: return "DualShock 4";
            case 0x0ce6: return "DualSense";
            case 0x0df2: return "DualSense Edge";
        }
    }
    if (d->name[0] != 0)
        return d->name;
    switch (d->vendor_id) {
        case 0x045e: return "Xbox controller";
        case 0x057e: return "Nintendo controller";
        case 0x2dc8: return "8BitDo controller";
    }
    return "";
}

// Cut to size, and only what the PSP app's font has.
static void copy_name(char* out, const char* name) {
    int n = 0;
    for (; *name != 0 && n < BB_PAD_NAME - 1; name++) {
        if (*name >= ' ' && *name <= '~')
            out[n++] = *name;
    }
    out[n] = 0;
}

// The address a controller is paired under.
static void pad_address(const uni_hid_device_t* d, uint8_t* addr, uint8_t* type) {
    memcpy(addr, d->conn.btaddr, 6);
    *type = BB_PAD_CLASSIC;
    if (gap_get_connection_type(d->conn.handle) == GAP_CONNECTION_LE) {
        // An LE controller may use a changing address on the air.
        int address_type = BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t identity;
        int index = sm_le_device_index(d->conn.handle);
        if (index >= 0)
            le_device_db_info(index, &address_type, identity, NULL);
        if (address_type != BD_ADDR_TYPE_UNKNOWN)
            memcpy(addr, identity, 6);
        else
            address_type = BD_ADDR_TYPE_LE_PUBLIC;
        *type = BB_PAD_LE + address_type;
    }
}

// ---- The list ---------------------------------------------------------------

static pad_t* add_pad(pad_t* list, int* count, const uint8_t* addr, uint8_t type) {
    for (int i = 0; i < *count; i++) {
        if (same_pad(list[i].addr, list[i].type, addr, type))
            return &list[i];
    }
    if (*count == BB_MAX_PADS)
        return NULL;
    pad_t* p = &list[(*count)++];
    memcpy(p->addr, addr, 6);
    p->type = type;
    int name = find_name(addr, type);
    if (name >= 0)
        memcpy(p->name, g_names[name].name, BB_PAD_NAME);
    return p;
}

static void refresh(void) {
    static pad_t list[BB_MAX_PADS];
    int count = 0;
    memset(list, 0, sizeof(list));

    // Connected ones first, so they are never left out. Some, such as the
    // DualShock 3, aren't in the stored pairings at all.
    uni_hid_device_t* d;
    for (int i = 0; (d = bb_ready_device(i)) != NULL; i++) {
        uint8_t addr[6], type;
        pad_address(d, addr, &type);
        pad_t* p = add_pad(list, &count, addr, type);
        if (p == NULL)
            continue;
        p->flags = BB_PAD_CONNECTED | (i == 0 ? BB_PAD_IN_USE : 0);
        p->battery = bb_battery_percent(d);
        if (p->name[0] == 0)
            copy_name(p->name, pad_name(d));
    }

    btstack_link_key_iterator_t it;
    if (gap_link_key_iterator_init(&it)) {
        bd_addr_t addr;
        link_key_t key;
        link_key_type_t key_type;
        while (gap_link_key_iterator_get_next(&it, addr, key, &key_type))
            add_pad(list, &count, addr, BB_PAD_CLASSIC);
        gap_link_key_iterator_done(&it);
    }
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int address_type = BD_ADDR_TYPE_UNKNOWN;
        bd_addr_t addr;
        le_device_db_info(i, &address_type, addr, NULL);
        if (address_type != BD_ADDR_TYPE_UNKNOWN)
            add_pad(list, &count, addr, BB_PAD_LE + address_type);
    }

    if (count == g_count && memcmp(list, g_pads, sizeof(list)) == 0)
        return;
    critical_section_enter_blocking(&g_lock);
    memcpy(g_pads, list, sizeof(g_pads));
    g_count = (uint8_t)count;
    g_list_id++;
    critical_section_exit(&g_lock);
}

// The battery changes too often for a refresh, so only the number is replaced.
static void update_batteries(void) {
    uni_hid_device_t* d;
    for (int i = 0; (d = bb_ready_device(i)) != NULL; i++) {
        uint8_t addr[6], type;
        pad_address(d, addr, &type);
        uint8_t battery = bb_battery_percent(d);
        critical_section_enter_blocking(&g_lock);
        for (int j = 0; j < g_count; j++) {
            if (same_pad(g_pads[j].addr, g_pads[j].type, addr, type))
                g_pads[j].battery = battery;
        }
        critical_section_exit(&g_lock);
    }
}

static void forget(const uint8_t* address, uint8_t type) {
    bd_addr_t addr;
    memcpy(addr, address, 6);
    printf("BB forgetting %s\n", bd_addr_to_str(addr));

    uni_hid_device_t* d;
    for (int i = 0; (d = bb_ready_device(i)) != NULL; i++) {
        uint8_t a[6], t;
        pad_address(d, a, &t);
        if (!same_pad(a, t, addr, type))
            continue;
        bb_expect_disconnect(d);
        uni_bt_disconnect_device_safe(uni_hid_device_get_idx_for_instance(d));
    }
    if (type == BB_PAD_CLASSIC)
        gap_drop_link_key_for_bd_addr(addr);
    else
        gap_delete_bonding((bd_addr_type_t)(type - BB_PAD_LE), addr);

    int name = find_name(addr, type);
    if (name >= 0) {
        memset(&g_names[name], 0, sizeof(name_t));
        write_name(name);
    }
}

// Disconnected by the host, most controllers turn themselves off.
static void turn_off(void) {
    int count = 0;
    while (bb_ready_device(count) != NULL)
        count++;
    // The one in use last, so that no other one takes over.
    while (count > 0) {
        uni_hid_device_t* d = bb_ready_device(--count);
        bb_expect_disconnect(d);
        uni_bt_disconnect_device_safe(uni_hid_device_get_idx_for_instance(d));
    }
}

void bb_pads_on_ready(const uni_hid_device_t* d) {
    name_t n;
    memset(&n, 0, sizeof(n));
    pad_address(d, n.addr, &n.type);
    copy_name(n.name, pad_name(d));
    g_dirty = true;
    if (n.name[0] == 0)
        return;

    int slot = find_name(n.addr, n.type);
    if (slot >= 0 && strcmp(g_names[slot].name, n.name) == 0)
        return;  // don't wear out the flash
    for (int i = 0; slot < 0 && i < BB_MAX_PADS; i++) {
        if (g_names[i].name[0] == 0)
            slot = i;
    }
    // All in use: take one whose controller isn't paired any more.
    for (int i = 0; slot < 0 && i < BB_MAX_PADS; i++) {
        bool paired = false;
        for (int j = 0; j < g_count; j++)
            paired |= same_pad(g_names[i].addr, g_names[i].type, g_pads[j].addr, g_pads[j].type);
        if (!paired)
            slot = i;
    }
    if (slot < 0)
        return;
    g_names[slot] = n;
    write_name(slot);
}

void bb_pads_on_disconnected(void) {
    g_dirty = true;
}

void bb_pads_on_drop(uint8_t reason, uint8_t battery) {
    critical_section_enter_blocking(&g_lock);
    if (g_drops < 255)
        g_drops++;
    g_drop_reason = reason;
    g_drop_battery = battery;
    g_drop_ms = to_ms_since_boot(get_absolute_time());
    critical_section_exit(&g_lock);
}

static void tick(btstack_timer_source_t* ts) {
    critical_section_enter_blocking(&g_lock);
    bb_command_packet c = g_command;
    critical_section_exit(&g_lock);
    if (c.id != 0) {
        if (c.command == BB_CMD_FORGET)
            forget(c.addr, c.type);
        else if (c.command == BB_CMD_TURN_OFF)
            turn_off();
        refresh();
        g_again_ticks = REFRESH_AGAIN_TICKS;
        critical_section_enter_blocking(&g_lock);
        g_done_id = c.id;
        g_command.id = 0;
        critical_section_exit(&g_lock);
    }
    if (g_dirty) {
        g_dirty = false;
        g_again_ticks = REFRESH_AGAIN_TICKS;
        refresh();
    } else if (g_again_ticks > 0 && --g_again_ticks == 0) {
        refresh();
    }
    if (++g_battery_ticks >= BATTERY_TICKS) {
        g_battery_ticks = 0;
        update_batteries();
    }
    btstack_run_loop_set_timer(ts, TICK_MS);
    btstack_run_loop_add_timer(ts);
}

void bb_pads_start(void) {
    load_names();
    btstack_run_loop_set_timer_handler(&g_timer, tick);
    btstack_run_loop_set_timer(&g_timer, TICK_MS);
    btstack_run_loop_add_timer(&g_timer);
}

// ---- Core 1 -----------------------------------------------------------------

void bb_pads_next_packet(bb_pad_packet* out) {
    memset(out, 0, sizeof(*out));
    out->magic = BB_MAGIC_PAD;
    out->version = BB_PROTOCOL_VERSION;
    out->index = BB_NO_PAD;

    critical_section_enter_blocking(&g_lock);
    out->list_id = g_list_id;
    out->count = g_count;
    out->done_id = g_done_id;
    if (g_count > 0) {
        if (g_next >= g_count)
            g_next = 0;
        const pad_t* p = &g_pads[g_next];
        out->index = g_next++;
        out->type = p->type;
        out->flags = p->flags;
        out->battery = p->battery;
        memcpy(out->addr, p->addr, sizeof(out->addr));
        memcpy(out->name, p->name, sizeof(out->name));
    }
    critical_section_exit(&g_lock);
}

void bb_pads_fill_drop(bb_info_packet* out) {
    critical_section_enter_blocking(&g_lock);
    out->drops = g_drops;
    out->drop_reason = g_drop_reason;
    out->drop_battery = g_drop_battery;
    out->drop_age_s = g_drops ? (to_ms_since_boot(get_absolute_time()) - g_drop_ms) / 1000 : 0;
    critical_section_exit(&g_lock);
}

void bb_pads_command(const bb_command_packet* c) {
    critical_section_enter_blocking(&g_lock);
    // The PSP may not know the last id when it sends this one, and doing it
    // twice is harmless.
    if ((c->id != g_done_id || c->command == BB_CMD_TURN_OFF) && g_command.id == 0)
        g_command = *c;
    critical_section_exit(&g_lock);
}
