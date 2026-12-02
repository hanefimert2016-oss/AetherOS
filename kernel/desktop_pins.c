/* =============================================================================
 *  FalconOS — desktop shortcut pinning  (v5)
 * -----------------------------------------------------------------------------
 *  Users can pin any app from Launchpad to the desktop with `P` while the
 *  Launchpad cursor is on the tile.  Pinned shortcuts render as small icon
 *  tiles down the left edge of the desktop, between the menu bar and the
 *  dock, click-to-launch.
 *
 *  State is held in a 16-slot bitmap keyed by app id.  Order on screen is
 *  insertion order (track via an array).
 *
 *  Hit-testing happens in input_click() and is consumed before the menu-bar
 *  / dock click handlers see the event.
 * ============================================================================= */
#include "falcon.h"

#define MAX_PINS 16

static i32 g_pin_ids[MAX_PINS];
static i32 g_pin_n = 0;

bool desktop_pin_is_pinned(i32 app_id)
{
    for (i32 i = 0; i < g_pin_n; i++) if (g_pin_ids[i] == app_id) return true;
    return false;
}

bool desktop_pin_toggle(i32 app_id)
{
    for (i32 i = 0; i < g_pin_n; i++) {
        if (g_pin_ids[i] == app_id) {
            for (i32 j = i + 1; j < g_pin_n; j++) g_pin_ids[j-1] = g_pin_ids[j];
            g_pin_n--;
            return false;
        }
    }
    if (g_pin_n < MAX_PINS) {
        g_pin_ids[g_pin_n++] = app_id;
        return true;
    }
    return false;
}

/* --------------------------------------------------------------------------- */
/* Shared draw/hit-test grid fits the actual desktop work area. */
static void pin_geometry(i32 index,i32 *x,i32 *y,i32 *tile)
{
    *tile=78;
    i32 top=SET.widgets_shown?180:52;
    i32 rows=((i32)FB.height-112-top)/94;
    if(rows<1)rows=1;
    *x=22+(index/rows)*108;
    *y=top+(index%rows)*94;
}

void desktop_pins_render(u32 frame)
{
    if (g_pin_n == 0) return;

    for (i32 i = 0; i < g_pin_n; i++) {
        i32 x,ty,tile;pin_geometry(i,&x,&ty,&tile);
        if(x+tile>(i32)FB.width)break;
        i32 cx = x + tile / 2;
        i32 cy = ty + tile / 2;

        /* glass tile */
        gfx_round_rect_a(x, ty, tile, tile, 16, PAL_PANEL, 230);
        gfx_round_outline(x, ty, tile, tile, 16, PAL_HAIRLINE);
        /* app icon (uses apps' draw_icon hook) */
        apps_draw_icon(g_pin_ids[i], cx, cy - 8);
        /* label */
        gfx_text_centered(cx, ty + tile - 18, apps_display_name(g_pin_ids[i]), PAL_TEXT);
    }
}

bool desktop_pins_input_click(i32 mx, i32 my)
{
    if (g_pin_n == 0) return false;
    for (i32 i = 0; i < g_pin_n; i++) {
        i32 x,ty,tile;pin_geometry(i,&x,&ty,&tile);
        if(x+tile>(i32)FB.width)break;
        if (mx>=x&&mx<x+tile&&my>=ty&&my<ty+tile) {
            apps_open(g_pin_ids[i]);
            return true;
        }
    }
    return false;
}
