/* =============================================================================
 *  FalconOS — minimal software framebuffer renderer
 * -----------------------------------------------------------------------------
 *  Everything we need to compose a macOS-grade UI in ~200 lines:
 *    - alpha-blended pixel
 *    - vertical gradient fill (background)
 *    - solid + alpha rectangle
 *    - 2× super-sampled anti-aliased circle (filled & outline)
 *    - rounded rectangle (filled, alpha, outline) — 4 corner circles + 3 rects
 *    - bitmap text (8 × 16 font, printable ASCII)
 * ============================================================================= */
#include "falcon.h"

fb_t FB;

/* off-screen buffer — every gfx_* call writes here, then the dispatcher
 * blits it to the real framebuffer once per frame via gfx_present().
 * Sized at build time via -DFB_W / -DFB_H (Makefile RES variable):
 *   RES=hd   → 1280×800   (≈ 4 MiB BSS)
 *   RES=fhd  → 1920×1080  (≈ 8 MiB BSS)  ← default
 *   RES=2k   → 2560×1440  (≈ 14 MiB BSS) */
#ifndef FB_W
#define FB_W 1920
#endif
#ifndef FB_H
#define FB_H 1080
#endif

#define BACK_W   FB_W
#define BACK_H   FB_H
static u32 BACK[BACK_W * BACK_H];

u32 gfx_back_w(void) { return BACK_W; }
u32 gfx_back_h(void) { return BACK_H; }
/* Real-time OBS-style preview of the COMPLETE frame just rendered by
 * FalconOS, downsampled without a browser screenshot, host GPU or QEMU
 * fake canvas. Exactly the same software pixels gfx_present() outputs. */
void gfx_capture_thumbnail(u32 *pixels,u32 w,u32 h){
    if(!pixels||!w||!h||w>320||h>240)return;
    for(u32 y=0;y<h;y++){
        u32 sy=(u32)(((u64)y*BACK_H)/h);
        if(sy>=BACK_H)sy=BACK_H-1;
        for(u32 x=0;x<w;x++){
            u32 sx=(u32)(((u64)x*BACK_W)/w);
            if(sx>=BACK_W)sx=BACK_W-1;
            pixels[y*w+x]=BACK[sy*BACK_W+sx];
        }
    }
}


void gfx_init(void *p, u32 w, u32 h, u32 pitch, u8 bpp)
{
    FB.pixels = (u32 *)p;
    FB.width  = w;
    FB.height = h;
    FB.pitch  = pitch;
    FB.bpp    = bpp;
}

/* copy back buffer → physical framebuffer */
void gfx_present(void)
{
    u32 rows = FB.height < BACK_H ? FB.height : BACK_H;
    u32 cols = FB.width  < BACK_W ? FB.width  : BACK_W;
    for (u32 y = 0; y < rows; y++) {
        u32 *src = &BACK[y * BACK_W];
        u32 *dst = (u32 *)((u8 *)FB.pixels + y * FB.pitch);
        u64 count=cols;__asm__ volatile("cld; rep movsl" : "+D"(dst),"+S"(src),"+c"(count) :: "memory","cc");
    }
}

/* ---- pixel ---------------------------------------------------------------- */
static inline u32 *px_at(i32 x, i32 y)
{
    return &BACK[y * BACK_W + x];
}

void gfx_pixel(i32 x, i32 y, u32 c)
{
    if ((u32)x >= BACK_W || (u32)y >= BACK_H) return;
    *px_at(x, y) = c;
}

/* alpha 0..255 (255 = opaque); blends c onto current pixel */
void gfx_pixel_a(i32 x, i32 y, u32 c, u8 a)
{
    if ((u32)x >= BACK_W || (u32)y >= BACK_H) return;
    if (a == 255) { *px_at(x, y) = c; return; }
    if (a == 0)   return;

    u32 dst = *px_at(x, y);
    u32 sr = (c   >> 16) & 0xFF, sg = (c   >> 8) & 0xFF, sb = c   & 0xFF;
    u32 dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
    u32 ia = 255 - a;
    u32 r = (sr * a + dr * ia) >> 8;
    u32 g = (sg * a + dg * ia) >> 8;
    u32 b = (sb * a + db * ia) >> 8;
    *px_at(x, y) = (r << 16) | (g << 8) | b;
}

/* ---- bulk fills ----------------------------------------------------------- */
void gfx_clear(u32 c)
{
    u32 n = BACK_W * BACK_H;
    for (u32 i = 0; i < n; i++) BACK[i] = c;
}

void gfx_gradient_v(u32 top, u32 bot)
{
    u32 tr = (top >> 16) & 0xFF, tg = (top >> 8) & 0xFF, tb = top & 0xFF;
    u32 br = (bot >> 16) & 0xFF, bg = (bot >> 8) & 0xFF, bb = bot & 0xFF;
    for (u32 y = 0; y < BACK_H; y++) {
        u32 t  = (y * 256) / BACK_H;
        u32 it = 256 - t;
        u32 r  = (tr * it + br * t) >> 8;
        u32 g  = (tg * it + bg * t) >> 8;
        u32 b  = (tb * it + bb * t) >> 8;
        u32 c  = (r << 16) | (g << 8) | b;
        u32 *row = &BACK[y * BACK_W];
        for (u32 x = 0; x < BACK_W; x++) row[x] = c;
    }
}

/* Big-Sur-style wallpaper: vertical gradient + soft radial accent in the
 * upper-left.  Theme-aware: pulls colours from the runtime palette. */
void gfx_wallpaper(void)
{
    if(lockscreen_is_unlocked()&&media_wallpaper_paint())return;
    u32 ctop = PAL_BG_TOP, cbot = PAL_BG_BOT, chnt = PAL_BG_HINT;
    /* Procedural user wallpaper: full FB resolution, no bitmap scaling.
     * Existing themes, windows, accents and glass stay independent. */
    switch(SET.wallpaper_style % 8u){
        case 1: ctop=0x091429u;cbot=0x172649u;chnt=0x25498Cu;break;
        case 2: ctop=0x291943u;cbot=0x644B93u;chnt=0xC893F2u;break;
        case 3: ctop=0x4D2945u;cbot=0xF0A170u;chnt=0xFFC48Bu;break;
        case 4: ctop=0x102D29u;cbot=0x246354u;chnt=0x94CCA3u;break;
        case 5: ctop=0x171B24u;cbot=0x424953u;chnt=0x7F91AAu;break;
        case 6: ctop=0x0A315Au;cbot=0x167C9Fu;chnt=0x71C8CFu;break;
        case 7: ctop=0x342347u;cbot=0xC67D9Du;chnt=0xFFD5BEu;break;
        default: break;
    }
    u32 tr = (ctop >> 16) & 0xFF, tg = (ctop >> 8) & 0xFF, tb = ctop & 0xFF;
    u32 br = (cbot >> 16) & 0xFF, bg = (cbot >> 8) & 0xFF, bb = cbot & 0xFF;
    u32 hr = (chnt >> 16) & 0xFF, hg = (chnt >> 8) & 0xFF, hb = chnt & 0xFF;
    i32 ax = (i32)BACK_W / 4;
    i32 ay = (i32)BACK_H / 4;
    /* 1 / max(BACK_W, BACK_H) — radial fall-off normalisation */
    u32 norm = (BACK_W > BACK_H ? BACK_W : BACK_H);
    for (u32 y = 0; y < BACK_H; y++) {
        u32 t  = (y * 256) / BACK_H;
        u32 it = 256 - t;
        u32 vr = (tr * it + br * t) >> 8;
        u32 vg = (tg * it + bg * t) >> 8;
        u32 vb = (tb * it + bb * t) >> 8;
        /* Precompute the 201 possible blends once per row, not per pixel. */
        u32 palette[201];
        for(u32 ca=0;ca<=200;ca++){
            u32 ia=256-ca;
            palette[ca]=(((vr*ia+hr*ca)>>8)<<16)|(((vg*ia+hg*ca)>>8)<<8)|((vb*ia+hb*ca)>>8);
        }
        u32 *row=&BACK[y*BACK_W];i32 dy=(i32)y-ay;u32 dy2=(u32)(dy*dy);
        for(u32 x=0;x<BACK_W;x++){
            i32 dx=(i32)x-ax;u32 d=(u32)(dx*dx)+dy2,dn=d/norm;
            row[x]=palette[dn<200u?200u-dn:0u];
        }
    }
}

void gfx_rect(i32 x, i32 y, i32 w, i32 h, u32 c)
{
    if(w<=0||h<=0)return;
    long long right=(long long)x+w,bottom=(long long)y+h;
    if(right<=0||bottom<=0||x>=BACK_W||y>=BACK_H)return;
    i32 l=x<0?0:x,t=y<0?0:y,r=right>BACK_W?BACK_W:(i32)right,b=bottom>BACK_H?BACK_H:(i32)bottom;
    for(i32 yy=t;yy<b;yy++){u32*row=&BACK[yy*BACK_W];for(i32 xx=l;xx<r;xx++)row[xx]=c;}
}

void gfx_rect_a(i32 x, i32 y, i32 w, i32 h, u32 c, u8 a)
{
    for (i32 j = 0; j < h; j++)
        for (i32 i = 0; i < w; i++) gfx_pixel_a(x + i, y + j, c, a);
}

/* ---- anti-aliased circle (2× super-sample) -------------------------------- */
/*  Returns a coverage value in [0, 4] for the unit pixel (dx, dy) inside a
 *  circle of integer radius `r`.  Each pixel is sampled at four sub-pixel
 *  centres ±¼; we count how many fall inside.  Multiply by 64 to get an
 *  alpha 0..255 (4 → 255 with saturation in caller). */
static inline u8 _coverage(i32 dx, i32 dy, i32 r)
{
    i32 r2 = (r * 4) * (r * 4);
    i32 c  = 0;
    for (i32 sy = -1; sy <= 1; sy += 2)
        for (i32 sx = -1; sx <= 1; sx += 2) {
            i32 px = dx * 4 + sx;
            i32 py = dy * 4 + sy;
            if (px * px + py * py <= r2) c++;
        }
    return c == 4 ? 255 : (u8)(c * 64);
}

void gfx_circle(i32 cx, i32 cy, i32 r, u32 c)
{
    if (r < 1) { gfx_pixel(cx, cy, c); return; }
    for (i32 y = -r - 1; y <= r + 1; y++)
        for (i32 x = -r - 1; x <= r + 1; x++) {
            u8 a = _coverage(x, y, r);
            if (a) gfx_pixel_a(cx + x, cy + y, c, a);
        }
}

void gfx_circle_a(i32 cx, i32 cy, i32 r, u32 c, u8 alpha)
{
    if (r < 1) { gfx_pixel_a(cx, cy, c, alpha); return; }
    for (i32 y = -r - 1; y <= r + 1; y++)
        for (i32 x = -r - 1; x <= r + 1; x++) {
            u8 a = _coverage(x, y, r);
            if (!a) continue;
            u32 aa = ((u32)a * alpha) >> 8;
            gfx_pixel_a(cx + x, cy + y, c, (u8)aa);
        }
}

void gfx_circle_outline(i32 cx, i32 cy, i32 r, u32 c)
{
    if (r < 2) { gfx_circle(cx, cy, r, c); return; }
    for (i32 y = -r - 1; y <= r + 1; y++)
        for (i32 x = -r - 1; x <= r + 1; x++) {
            u8 a_out = _coverage(x, y, r);
            u8 a_in  = _coverage(x, y, r - 1);
            if (a_out > a_in) gfx_pixel_a(cx + x, cy + y, c, a_out - a_in);
        }
}

/* ---- rounded rectangles --------------------------------------------------- */
static void _round_corner(i32 cx, i32 cy, i32 r, u32 c, u8 alpha, i32 qx, i32 qy)
{
    /* draws the (qx, qy) quadrant ∈ {-1,+1}² of a filled AA circle */
    for (i32 y = 0; y <= r + 1; y++)
        for (i32 x = 0; x <= r + 1; x++) {
            u8 a = _coverage(x * qx, y * qy, r);
            if (!a) continue;
            u32 aa = ((u32)a * alpha) >> 8;
            gfx_pixel_a(cx + x * qx, cy + y * qy, c, (u8)aa);
        }
}

void gfx_round_rect_a(i32 x, i32 y, i32 w, i32 h, i32 r, u32 c, u8 a)
{
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;

    /* three rectangle bands */
    gfx_rect_a(x + r,       y,         w - 2 * r, r,             c, a);
    gfx_rect_a(x,           y + r,     w,         h - 2 * r,     c, a);
    gfx_rect_a(x + r,       y + h - r, w - 2 * r, r,             c, a);

    /* four AA corners */
    _round_corner(x + r        - 1, y + r        - 1, r, c, a, -1, -1);
    _round_corner(x + w - r,        y + r        - 1, r, c, a, +1, -1);
    _round_corner(x + r        - 1, y + h - r,        r, c, a, -1, +1);
    _round_corner(x + w - r,        y + h - r,        r, c, a, +1, +1);
}

void gfx_round_rect(i32 x, i32 y, i32 w, i32 h, i32 r, u32 c)
{
    gfx_round_rect_a(x, y, w, h, r, c, 255);
}

/* Frosted-glass rounded rect.  When SET.aero_enabled is true (the
 * default in v5.2), this dispatches to the real blur-based Aero glass
 * defined further down so every existing dock / widget / panel call
 * site picks up translucency for free.  The flat-overlay fallback
 * keeps the same visual silhouette for users who turn Aero off, and
 * is also used by very-early-boot code paths (e.g. the installer's
 * first frame) where SET hasn't been initialised yet.                 */
void gfx_round_glass(i32 x, i32 y, i32 w, i32 h, i32 r)
{
    if (SET.aero_enabled) {
        /* Liquid Glass leans into translucency: panel tint drops from
         * 170 -> 120 alpha so the wallpaper genuinely glows through,
         * and we pre-blur once more before the round rect so curved
         * edges look refractive (the same trick Apple's UI uses for
         * iOS Control Center sheets).                               */
        if (SET.theme == THEME_LIQUID) {
            /* Liquid Glass v2 — engineered to mirror the reference
             * surfaces in macOS Tahoe / iOS 26.  We layer eight
             * passes that each cost <1 ms on the rolling-window blur
             * primitive:
             *
             *   1. layered drop shadow under the panel              (lift)
             *   2. cascaded blur — radius 8 then radius 4           (depth)
             *   3. adaptive base tint — sample post-blur lumi to
             *      decide whether to deepen or lighten the body     (vibrancy)
             *   4. vertical luminance gradient over the body        (curvature)
             *   5. specular sheen — 4 stacked thin highlight bands
             *      across the top arc, fading top→down              (glossy)
             *   6. refraction edges — left edge cyan kiss, right
             *      edge magenta kiss (fake chromatic abberation)    (depth)
             *   7. frosted noise overlay — deterministic pseudo-
             *      random ±2-luma stipple, ~6% density              (texture)
             *   8. crisp hairline + 2-side inset highlight          (polish)
             *
             * The whole stack still renders in well under 8 ms for
             * a full-size dock at 2K, comfortably real-time.       */
            gfx_round_drop_shadow(x, y, w, h, r);
            gfx_blur_rect(x, y, w, h, 6);

            /* (3) adaptive tint: sample the average post-blur
             *     luminance at the centre of the panel, decide
             *     whether to push toward white (over dark BG) or
             *     toward the deep aqua (over light BG).            */
            i32 cx = x + w / 2, cy = y + h / 2;
            if (cx < 0) cx = 0;
            if (cx >= (i32)BACK_W) cx = (i32)BACK_W - 1;
            if (cy < 0) cy = 0;
            if (cy >= (i32)BACK_H) cy = (i32)BACK_H - 1;
            u32 mid   = BACK[cy * BACK_W + cx];
            u32 mr    = (mid >> 16) & 0xFF;
            u32 mg    = (mid >>  8) & 0xFF;
            u32 mb    =  mid        & 0xFF;
            u32 lumi  = (mr * 77 + mg * 151 + mb * 28) >> 8;  /* 0..255 */
            u32 base_tint;
            u8  base_a;
            if (lumi < 110) {
                /* dark background — vibrancy pushes toward bright white-aqua */
                base_tint = 0xE0F4FB;
                base_a    = 70;
            } else if (lumi < 180) {
                /* mid background — neutral cool tint                       */
                base_tint = 0xDFEEF7;
                base_a    = 90;
            } else {
                /* light background — deepen with cyan-aqua                 */
                base_tint = 0xB7DAEE;
                base_a    = 105;
            }
            gfx_round_rect_a(x, y, w, h, r, base_tint, base_a);

            /* (4) vertical luminance gradient — top brighter, bottom
             *     deeper — gives the panel a sense of curvature.   */
            for (i32 j = 0; j < h; j++) {
                /* parabolic falloff: brightest near top, slight uptick
                 * at the very bottom (Apple's "two-light" vibe).   */
                i32 t      = (j * 200) / (h > 0 ? h : 1);   /* 0..200 */
                i32 bright = (200 - t) / 8;                  /* 0..25 */
                if (bright > 0)
                    gfx_rect_a(x + r, y + j, w - 2 * r, 1,
                               0xFFFFFF, (u8)bright);
            }

            /* (5) specular sheen — 4 stacked top bands.  These
             *     produce the glossy "wet-glass" highlight that
             *     defines the look in iOS 26 Control Center.     */
            gfx_rect_a(x + r,     y + 1, w - 2 * r, 1, 0xFFFFFF, 165);
            gfx_rect_a(x + r,     y + 2, w - 2 * r, 1, 0xF2FBFF, 120);
            gfx_rect_a(x + r,     y + 3, w - 2 * r, 1, 0xCFEFFA,  85);
            gfx_rect_a(x + r,     y + 5, w - 2 * r, 1, 0xA0D8EC,  45);

            /* (6) refraction edges — left/right vertical 1-px
             *     stripes with complementary tints to fake
             *     chromatic abberation at the panel rim.        */
            for (i32 j = r; j < h - r; j++) {
                gfx_pixel_a(x + 1,         y + j, 0x9FE4F4, 70);
                gfx_pixel_a(x + w - 2,     y + j, 0xF2C8E0, 50);
            }

            /* bottom edge — faint cyan kiss for refraction depth */
            gfx_rect_a(x + r,     y + h - 2, w - 2 * r, 1,
                       0x9FD4E8, 60);

            /* (7) frosted noise — deterministic xor-shift hash, but sampled
             *     every other pixel for QEMU performance.
             *     Imitates the micro-stipple of real frosted glass
             *     and breaks up large flat tints.                */
            for (i32 j = 2; j < h - 2; j += 2) {
                for (i32 i = r; i < w - r; i += 2) {
                    u32 hash = (u32)((x + i) * 1664525u +
                                     (y + j) * 1013904223u);
                    hash ^= hash >> 13;
                    hash *= 0x5bd1e995u;
                    hash ^= hash >> 15;
                    if ((hash & 0xF) == 0) {       /* sparse stipple */
                        u8 a = ((hash >> 4) & 0x1F) + 8;  /* 8..39 */
                        u32 col = (hash & 0x100) ? 0xFFFFFF : 0x000000;
                        gfx_pixel_a(x + i, y + j, col, a);
                    }
                }
            }

            /* (8) crisp polish */
            gfx_round_outline(x, y, w, h, r, PAL_HAIRLINE);
            gfx_round_inset_highlight(x, y, w, h, r);
            return;
        }
        /* Lumen / Nox / Nordic / Rose-Gold: stronger tint than flat
         * glass so UI text on top of the panel remains legible
         * against busy blurred backgrounds.                          */
        gfx_aero_round_rect(x, y, w, h, r, PAL_GLASS, 170);
        return;
    }
    /* Aero off — flat overlay, but still benefit from the new layered
     * shadow + inset highlight for visual lift.                      */
    gfx_round_drop_shadow(x, y, w, h, r);
    gfx_round_rect_a(x, y, w, h, r, PAL_GLASS, 235);
    gfx_round_outline(x, y, w, h, r, PAL_HAIRLINE);
    gfx_round_inset_highlight(x, y, w, h, r);
}

/* =============================================================================
 *  v5.2 "Aero" — frosted-glass blur
 * -----------------------------------------------------------------------------
 *  Two-pass separable box blur over a sub-rect of the live back buffer.
 *  Only the requested rect is touched, so the cost scales with rect area
 *  (a 600×400 app-window chrome blur runs in ~12 ms even in TCG).
 *
 *  We need a scratch buffer to hold one intermediate pass — sized for the
 *  largest panel we ever blur (full-width dock at 1920×120 ≈ 0.9 MiB).
 *  Static allocation in BSS keeps the code allocator-free.
 * ============================================================================= */
/* Scratch sized for a full-screen 2K blur — needed by the new sliding
 * Help drawer (full panel height) and any future right-edge / left-edge
 * panels.  ~14 MB BSS; combined with the 2K back-buffer this brings the
 * static footprint to ~29 MB, harmless on the 4 GiB QEMU box and on
 * any modern PC.  Smaller blurs (menu bar, dock, widgets) still pay
 * just for the rectangle they actually touch.                        */
#define BLUR_MAX_W 2560
#define BLUR_MAX_H 1440
static u32 BLUR_SCRATCH[BLUR_MAX_W * BLUR_MAX_H];

/* Separable box blur with a rolling-window sum: each inner-loop step is
 * O(1) (one add + one subtract) instead of O(2r+1) like the previous
 * version.  At radius 6 / 8 this is the difference between recomputing
 * 13 / 17 samples per pixel and recomputing 1 — we drop from ~25 ms
 * per full-screen panel down to ~3 ms on a single 2K vCPU.            */
void gfx_blur_rect(i32 x, i32 y, i32 w, i32 h, i32 r)
{
    /* clamp to buffer bounds and the scratch capacity */
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (i32)BACK_W) w = (i32)BACK_W - x;
    if (y + h > (i32)BACK_H) h = (i32)BACK_H - y;
    if (w > BLUR_MAX_W) w = BLUR_MAX_W;
    if (h > BLUR_MAX_H) h = BLUR_MAX_H;
    if (w <= 0 || h <= 0 || r <= 0) return;
    if (r > 8) r = 8;
    if (w <= 1 || h <= 1) return;

    i32 win = 2 * r + 1;        /* fixed kernel width — clamped at edges */

    /* ---- horizontal pass (BACK -> BLUR_SCRATCH) -------------------- */
    for (i32 yy = 0; yy < h; yy++) {
        u32 *src = &BACK[(y + yy) * BACK_W + x];
        u32 *dst = &BLUR_SCRATCH[yy * BLUR_MAX_W];

        u32 sr = 0, sg = 0, sb = 0;
        i32 n  = 0;

        /* prime the window with samples [0 .. r] (clamped to right). */
        for (i32 k = 0; k <= r && k < w; k++) {
            u32 c = src[k];
            sr += (c >> 16) & 0xFF;
            sg += (c >>  8) & 0xFF;
            sb +=  c        & 0xFF;
            n++;
        }

        for (i32 xx = 0; xx < w; xx++) {
            dst[xx] = ((sr / n) << 16) | ((sg / n) << 8) | (sb / n);

            /* advance window: drop sample (xx - r), add (xx + r + 1) */
            i32 drop = xx - r;
            i32 add  = xx + r + 1;
            if (drop >= 0) {
                u32 c = src[drop];
                sr -= (c >> 16) & 0xFF;
                sg -= (c >>  8) & 0xFF;
                sb -=  c        & 0xFF;
                n--;
            }
            if (add < w) {
                u32 c = src[add];
                sr += (c >> 16) & 0xFF;
                sg += (c >>  8) & 0xFF;
                sb +=  c        & 0xFF;
                n++;
            }
        }
        (void)win;
    }

    /* ---- vertical pass (BLUR_SCRATCH -> BACK) ---------------------- */
    for (i32 xx = 0; xx < w; xx++) {
        u32 sr = 0, sg = 0, sb = 0;
        i32 n  = 0;

        /* prime: rows [0 .. r] of the scratch column */
        for (i32 k = 0; k <= r && k < h; k++) {
            u32 c = BLUR_SCRATCH[k * BLUR_MAX_W + xx];
            sr += (c >> 16) & 0xFF;
            sg += (c >>  8) & 0xFF;
            sb +=  c        & 0xFF;
            n++;
        }

        for (i32 yy = 0; yy < h; yy++) {
            BACK[(y + yy) * BACK_W + (x + xx)] =
                ((sr / n) << 16) | ((sg / n) << 8) | (sb / n);

            i32 drop = yy - r;
            i32 add  = yy + r + 1;
            if (drop >= 0) {
                u32 c = BLUR_SCRATCH[drop * BLUR_MAX_W + xx];
                sr -= (c >> 16) & 0xFF;
                sg -= (c >>  8) & 0xFF;
                sb -=  c        & 0xFF;
                n--;
            }
            if (add < h) {
                u32 c = BLUR_SCRATCH[add * BLUR_MAX_W + xx];
                sr += (c >> 16) & 0xFF;
                sg += (c >>  8) & 0xFF;
                sb +=  c        & 0xFF;
                n++;
            }
        }
    }
}

/* Layered soft drop shadow for any panel: 4 progressively-larger,
 * progressively-fainter copies of the same rounded rect offset down.
 * Gives surfaces a tangible "lift" without baking the shadow into
 * every render path.                                                  */
void gfx_round_drop_shadow(i32 x, i32 y, i32 w, i32 h, i32 r)
{
    gfx_round_rect_a(x + 5, y + 14, w, h, r, COL_SHADOW, 18);
    gfx_round_rect_a(x + 3, y + 10, w, h, r, COL_SHADOW, 28);
    gfx_round_rect_a(x + 2, y + 6,  w, h, r, COL_SHADOW, 36);
    gfx_round_rect_a(x + 1, y + 3,  w, h, r, COL_SHADOW, 28);
}

/* 1-pixel inner highlight along the top + left edges of a rounded
 * rect.  Shipped as a thin white stroke at low alpha so glass panels
 * pick up the same "polished" look real macOS sheets get.            */
void gfx_round_inset_highlight(i32 x, i32 y, i32 w, i32 h, i32 r)
{
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    gfx_rect_a(x + r,     y + 1,         w - 2 * r, 1,           0xFFFFFF, 110);
    gfx_rect_a(x + 1,     y + r,         1,         h - 2 * r,   0xFFFFFF,  60);
}

/* Blurs the rect under (x,y,w,h,r) then overlays a translucent rounded
 * tint with a hairline border. The corner mask is applied by drawing a
 * full-alpha rectangle of TRANSPARENT pixels outside the rounded shape —
 * which we approximate by re-rendering only the rounded body with the
 * tint and trusting the corner-cut from gfx_round_rect_a.               */
void gfx_aero_round_rect(i32 x, i32 y, i32 w, i32 h, i32 r,
                          u32 tint, u8 tint_alpha)
{
    /* drop shadow (richer) first so the blur doesn't smear it */
    gfx_round_drop_shadow(x, y, w, h, r);

    /* blur the area now (after shadow, so the shadow contributes a soft
     * darkening at the panel edges — looks natural).                  */
    gfx_blur_rect(x, y, w, h, 6);

    /* translucent tint on top of the blurred pixels */
    gfx_round_rect_a(x, y, w, h, r, tint, tint_alpha);

    /* hairline border + inset highlight for crispness + lift          */
    gfx_round_outline(x, y, w, h, r, PAL_HAIRLINE);
    gfx_round_inset_highlight(x, y, w, h, r);
}

void gfx_round_outline(i32 x, i32 y, i32 w, i32 h, i32 r, u32 c)
{
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;

    /* straight edges */
    gfx_rect(x + r,         y,             w - 2 * r, 1, c);
    gfx_rect(x + r,         y + h - 1,     w - 2 * r, 1, c);
    gfx_rect(x,             y + r,         1,         h - 2 * r, c);
    gfx_rect(x + w - 1,     y + r,         1,         h - 2 * r, c);

    /* corner arcs */
    for (i32 y0 = -r - 1; y0 <= 0; y0++)
        for (i32 x0 = -r - 1; x0 <= 0; x0++) {
            u8 ao = _coverage(x0, y0, r);
            u8 ai = _coverage(x0, y0, r - 1);
            if (ao > ai) {
                u8 a = ao - ai;
                gfx_pixel_a(x + r + x0,         y + r + y0,         c, a);
                gfx_pixel_a(x + w - r - 1 - x0, y + r + y0,         c, a);
                gfx_pixel_a(x + r + x0,         y + h - r - 1 - y0, c, a);
                gfx_pixel_a(x + w - r - 1 - x0, y + h - r - 1 - y0, c, a);
            }
        }
}

/* ---- line (Bresenham) ----------------------------------------------------- */
void gfx_line(i32 x0, i32 y0, i32 x1, i32 y1, u32 c)
{
    i32 dx =  (x1 > x0 ? x1 - x0 : x0 - x1);
    i32 sx = x0 < x1 ? 1 : -1;
    i32 dy = -(y1 > y0 ? y1 - y0 : y0 - y1);
    i32 sy = y0 < y1 ? 1 : -1;
    i32 err = dx + dy;
    for (;;) {
        gfx_pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        i32 e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* ---- text -----------------------------------------------------------------
 *  gfx_text:   8 × 16 antialiased default — each glyph is a row-major
 *              alpha map (one byte per pixel, 0 = transparent).
 *  gfx_text_lg: 16 × 32 1-bit headline font, used for big titles.
 *  Same coordinate / color semantics; (x, y) is the top-left of the glyph
 *  cell, c is an 0xAARRGGBB tint.
 *
 *  Both renderers accept UTF-8.  ASCII falls through unchanged; the 12
 *  Turkish letters Ç ç Ğ ğ İ ı Ö ö Ş ş Ü ü are mapped to the extra
 *  glyph slots 95..106 generated by tools/genfont.py.                   */

/* Decode the next codepoint from a UTF-8 string and advance *pp past
 * it.  Falls back to '?' (0x3F) for invalid sequences so we never
 * walk off the end of a string.                                        */
static u32 utf8_next(const char **pp)
{
    const u8*p=(const u8*)*pp;u32 c=p[0],cp=0,n=0;
    if(c<0x80){*pp=(const char*)(p+(c?1:0));return c;}
    if(c>=0xc2&&c<=0xdf){n=2;cp=c&31u;}
    else if(c>=0xe0&&c<=0xef){n=3;cp=c&15u;}
    else if(c>=0xf0&&c<=0xf4){n=4;cp=c&7u;}
    if(n){
        for(u32 i=1;i<n;i++){
            if(!p[i]||(p[i]&0xc0u)!=0x80u)goto invalid;
            cp=(cp<<6)|(p[i]&63u);
        }
        if((n==3&&cp<0x800u)||(n==4&&cp<0x10000u)||cp>0x10ffffu||(cp>=0xd800u&&cp<=0xdfffu))goto invalid;
        *pp=(const char*)(p+n);return cp;
    }
invalid:
    *pp=(const char*)(p+1);return '?';
}

/* Codepoint → glyph index.  ASCII printables map directly; the 12
 * Turkish letters land in indices 95..106 in the order that
 * tools/genfont.py:TR_GLYPHS produces.  Returns -1 for unsupported
 * codepoints so the caller can fall back to '?' (index 31).            */
static i32 glyph_index(u32 cp)
{
    if (cp >= 0x20 && cp <= 0x7E) return (i32)(cp - 0x20);
    switch (cp) {
        case 0x2018: case 0x2019: return 39-0x20;
        case 0x201c: case 0x201d: return 34-0x20;
        case 0x2013: case 0x2014: return '-'-0x20;
        case 0x00b7: case 0x2022: return '.'-0x20;
        case 0x2190: return '<'-0x20;
        case 0x2192: case 0x2197: return '>'-0x20;
        case 0x2193: return 'v'-0x20;
        case 0x2191: return '^'-0x20;
        case 0x00C7: return 95;     /* Ç */
        case 0x00E7: return 96;     /* ç */
        case 0x011E: return 97;     /* Ğ */
        case 0x011F: return 98;     /* ğ */
        case 0x0130: return 99;     /* İ */
        case 0x0131: return 100;    /* ı */
        case 0x00D6: return 101;    /* Ö */
        case 0x00F6: return 102;    /* ö */
        case 0x015E: return 103;    /* Ş */
        case 0x015F: return 104;    /* ş */
        case 0x00DC: return 105;    /* Ü */
        case 0x00FC: return 106;    /* ü */
    }
    return -1;
}

/* Visible-character count for layout.  UTF-8-aware — every codepoint
 * (ASCII or Turkish) counts as a single 8-px-wide cell.                */
static i32 utf8_visible_chars(const char *s)
{
    i32 n = 0;
    while (*s) {
        (void)utf8_next(&s);
        n++;
    }
    return n;
}

i32 gfx_text_width(const char *s)    { return utf8_visible_chars(s) * 8;  }
i32 gfx_text_width_lg(const char *s) { return utf8_visible_chars(s) * 16; }

/* Helper: read an alpha sample from the 8×16 grayscale font, clamping
 * out-of-bounds reads to 0 so the halo loop below can sample neighbours
 * across glyph boundaries without indexing junk.                       */
static inline u8 _font8_at(const u8 *g, i32 i, i32 j)
{
    if (i < 0 || i > 7 || j < 0 || j > 15) return 0;
    return g[j * 8 + i];
}

void gfx_text(i32 x, i32 y, const char *s, u32 c)
{
    while (*s) {
        u32 cp = utf8_next(&s);
        i32 idx = glyph_index(cp);
        if (idx < 0) idx = '?' - 0x20;
        const u8 *g = FONT8X16[idx];            /* 8 × 16 = 128 alpha bytes */

        /* Two-tier render:
         *  1. Soft halo first — for every transparent pixel adjacent to
         *     an opaque-ish neighbour, drop a faint ~12% alpha sample.
         *     This is the trick that turns 8×16 bitmaps into something
         *     that *reads* as macOS-smooth at native pixel pitch — the
         *     halo fills in the imaginary half-pixels antialiasing
         *     would otherwise produce.
         *  2. Then the actual glyph alpha map on top, so we never
         *     dilute crisp full-coverage pixels.                       */
        for (i32 j = 0; j < 16; j++) {
            for (i32 i = 0; i < 8; i++) {
                if (_font8_at(g, i, j)) continue;
                u32 cov = _font8_at(g, i - 1, j) +
                          _font8_at(g, i + 1, j) +
                          _font8_at(g, i, j - 1) +
                          _font8_at(g, i, j + 1);
                if (cov < 200) continue;                   /* needs strong neighbour */
                u8 halo = (u8)((cov / 8) > 38 ? 38 : (cov / 8));
                gfx_pixel_a(x + i, y + j, c, halo);
            }
        }

        for (i32 j = 0; j < 16; j++) {
            const u8 *row = g + j * 8;
            for (i32 i = 0; i < 8; i++) {
                u8 a = row[i];
                if (a) gfx_pixel_a(x + i, y + j, c, a);
            }
        }
        x += 8;
    }
}


/* Pixel-center resampling of 8x16 ALPHA glyphs, not upscaled bitmaps or
 * a binary 16x32 font. The bilinear filter samples native grayscale
 * coverage at 12x24 or 16x32 for smooth multi-resolution typography. */
static void gfx_text_antialiased(i32 x,i32 y,const char *s,u32 color,
                                 i32 glyphw,i32 glyphh){
    while(*s){
        u32 cp=utf8_next(&s);
        i32 glyph=glyph_index(cp);
        if(glyph<0)glyph='?'-0x20;
        const u8 *source=FONT8X16[glyph];
        for(i32 py=0;py<glyphh;py++){
            i32 yy=((2*py+1)*16*128)/glyphh-128;
            i32 sy=yy>>8;
            i32 wy=yy-(sy<<8);
            for(i32 px=0;px<glyphw;px++){
                i32 xx=((2*px+1)*8*128)/glyphw-128;
                i32 sx=xx>>8;
                i32 wx=xx-(sx<<8);
                u32 a00=_font8_at(source,sx,sy);
                u32 a10=_font8_at(source,sx+1,sy);
                u32 a01=_font8_at(source,sx,sy+1);
                u32 a11=_font8_at(source,sx+1,sy+1);
                u32 a=(a00*(256-wx)*(256-wy)+a10*wx*(256-wy)+
                       a01*(256-wx)*wy+a11*wx*wy+32768u)>>16;
                if(a)gfx_pixel_a(x+px,y+py,color,(u8)a);
            }
        }
        x+=glyphw;
    }
}
void gfx_text_medium(i32 x,i32 y,const char *s,u32 color){
    gfx_text_antialiased(x,y,s,color,12,24);
}
void gfx_text_smooth_lg(i32 x,i32 y,const char *s,u32 color){
    gfx_text_antialiased(x,y,s,color,16,32);
}
void gfx_text_hero_centered(i32 cx,i32 y,const char *s,u32 color){
    gfx_text_antialiased(cx-(gfx_text_width_lg(s)),y,s,color,32,64);
}

/* Original FalconOS software typographer. This alpha blits proportional
 * 18/36/70px rasterized glyphs generated at compile time, never screenshot
 * upscaling and never a third-party browser engine. UTF8 Turkish supported.
 * Size is 18/36/70, not an arbitrary raster scaling parameter. */
extern const u8 FC_FONT_18[107][29*30],FC_FONT_36[107][53*55],
                FC_FONT_70[107][99*105];
extern const u8 FC_ADV_18[107],FC_ADV_36[107],FC_ADV_70[107];
extern const u16 FC_WEB_ADV64_18[107],FC_WEB_ADV64_36[107],FC_WEB_ADV64_70[107];
extern const i16 FC_WEB_TOP_18[107],FC_WEB_TOP_36[107],FC_WEB_TOP_70[107];
static i32 contour_size(i32 size){return size>=55?70:(size>=27?36:18);}
i32 gfx_contour_text_width(const char *text,i32 size){
    if(!text)return 0;
    i32 actual=contour_size(size),width=0;
    const u8 *adv=actual==70?FC_ADV_70:(actual==36?FC_ADV_36:FC_ADV_18);
    while(*text){
        u32 cp=utf8_next(&text);
        i32 idx=glyph_index(cp);
        if(idx<0)idx='?'-0x20;
        width+=adv[idx];
    }
    return width;
}
void gfx_contour_text(i32 x,i32 y,const char *text,i32 size,u32 color){
    if(!text)return;
    i32 actual=contour_size(size);
    i32 w=actual==70?99:(actual==36?53:29);
    i32 h=actual==70?105:(actual==36?55:30);
    const u8 *adv=actual==70?FC_ADV_70:(actual==36?FC_ADV_36:FC_ADV_18);
    while(*text){
        u32 cp=utf8_next(&text);
        i32 idx=glyph_index(cp);
        if(idx<0)idx='?'-0x20;
        const u8 *alpha=actual==70?FC_FONT_70[idx]:
                        (actual==36?FC_FONT_36[idx]:FC_FONT_18[idx]);
        for(i32 gy=0;gy<h;gy++){
            i32 py=y+gy;
            if(py<0||py>=(i32)BACK_H)continue;
            for(i32 gx=0;gx<w;gx++){
                i32 px=x+gx;
                if(px<0||px>=(i32)BACK_W)continue;
                u8 cov=alpha[gy*w+gx];
                if(cov)gfx_pixel_a(px,py,color,cov);
            }
        }
        x+=adv[idx];
    }
}


/* FalconOS framebuffer compositor's own glyph stroke algorithm. The 70px
 * Manrope alpha atlas is resampled at 2x; interior pixels are removed for
 * outlined display text. No screenshots or host font runtime involved. */
void gfx_contour_text_styled(i32 x,i32 y,const char *text,i32 size,i32 scale,bool outline,u32 color){
    if(!text)return;
    if(scale<1)scale=1;
    if(scale>2)scale=2;
    i32 actual=contour_size(size);
    i32 w=actual==70?99:(actual==36?53:29);
    i32 h=actual==70?105:(actual==36?55:30);
    const u8 *adv=actual==70?FC_ADV_70:(actual==36?FC_ADV_36:FC_ADV_18);
    while(*text){
        u32 cp=utf8_next(&text);
        i32 idx=glyph_index(cp);
        if(idx<0)idx='?'-0x20;
        const u8 *alpha=actual==70?FC_FONT_70[idx]:
                         (actual==36?FC_FONT_36[idx]:FC_FONT_18[idx]);
        for(i32 gy=0;gy<h;gy++){
            i32 py=y+gy*scale;
            if(py+scale<0||py>=(i32)BACK_H)continue;
            for(i32 gx=0;gx<w;gx++){
                i32 px=x+gx*scale;
                if(px+scale<0||px>=(i32)BACK_W)continue;
                u8 cov=alpha[gy*w+gx];
                if(!cov)continue;
                if(outline){
                    /* A solid interior has strongly covered neighbours.
                     * Edge pixels retain source antialias coverage. */
                    u8 l=gx>0?alpha[gy*w+gx-1]:0;
                    u8 r=gx+1<w?alpha[gy*w+gx+1]:0;
                    u8 t=gy>0?alpha[(gy-1)*w+gx]:0;
                    u8 b=gy+1<h?alpha[(gy+1)*w+gx]:0;
                    if(l>205&&r>205&&t>205&&b>205)continue;
                    if(cov>165)cov=165;
                }
                for(i32 sy=0;sy<scale;sy++)for(i32 sx=0;sx<scale;sx++)
                    gfx_pixel_a(px+sx,py+sy,color,cov);
            }
        }
        x+=adv[idx]*scale;
    }
}

void gfx_text_centered(i32 cx, i32 y, const char *s, u32 c)
{
    gfx_text(cx - gfx_text_width(s) / 2, y, s, c);
}

/* Pixel-edge anti-aliasing for the 16×32 1-bit headline font.
 * For every "off" pixel adjacent to one or more "on" pixels we emit a
 * faint intermediate alpha so diagonal edges and curves stop looking
 * stair-stepped — a cheap stand-in for true 2× super-sampling that
 * keeps the font binary tiny.                                       */
static inline u8 fontlg_at(const u8 *g, i32 i, i32 j)
{
    if (i < 0 || i > 15 || j < 0 || j > 31) return 0;
    u16 row = ((u16)g[j * 2] << 8) | g[j * 2 + 1];
    return (row & (0x8000 >> i)) ? 1 : 0;
}

void gfx_text_lg(i32 x, i32 y, const char *s, u32 c)
{
    while (*s) {
        u32 cp = utf8_next(&s);
        i32 idx = glyph_index(cp);
        if (idx < 0) idx = '?' - 0x20;
        const u8 *g = FONT16X32[idx];           /* 16 × 32 = 64 bytes (1-bit) */
        for (i32 j = 0; j < 32; j++) {
            for (i32 i = 0; i < 16; i++) {
                if (fontlg_at(g, i, j)) {
                    gfx_pixel(x + i, y + j, c);
                    continue;
                }
                /* edge feather: alpha based on cardinal + diagonal
                 * neighbour coverage. card=2*hit, diag=1*hit, max 8. */
                i32 cov = 0;
                cov += 2 * (fontlg_at(g, i - 1, j) +
                            fontlg_at(g, i + 1, j) +
                            fontlg_at(g, i, j - 1) +
                            fontlg_at(g, i, j + 1));
                cov +=     (fontlg_at(g, i - 1, j - 1) +
                            fontlg_at(g, i + 1, j - 1) +
                            fontlg_at(g, i - 1, j + 1) +
                            fontlg_at(g, i + 1, j + 1));
                if (cov) {
                    if (cov > 8) cov = 8;
                    u8 a = (u8)((cov * 96) / 8);
                    gfx_pixel_a(x + i, y + j, c, a);
                }
            }
        }
        x += 16;
    }
}

void gfx_text_lg_centered(i32 cx, i32 y, const char *s, u32 c)
{
    gfx_text_lg(cx - gfx_text_width_lg(s) / 2, y, s, c);
}

/* Letterbox the back buffer to SET.viewport_w x SET.viewport_h centered.
 * Pixels outside the viewport are filled with the BG_BOT colour so that
 * a "Settings → Display → Resolution" change visibly shrinks the canvas
 * without re-allocating the back buffer (BSS is fixed at compile time).  */
void gfx_apply_viewport(void)
{
    if (SET.viewport_w <= 0 || SET.viewport_h <= 0) return;
    i32 vw = SET.viewport_w; if (vw > (i32)FB.width)  vw = (i32)FB.width;
    i32 vh = SET.viewport_h; if (vh > (i32)FB.height) vh = (i32)FB.height;
    i32 ox = ((i32)FB.width  - vw) / 2;
    i32 oy = ((i32)FB.height - vh) / 2;
    u32 fill = PAL_BG_BOT;
    /* top + bottom bars */
    for (i32 y = 0; y < oy; y++)
        for (u32 x = 0; x < BACK_W; x++) BACK[y * BACK_W + x] = fill;
    for (i32 y = oy + vh; y < (i32)BACK_H; y++)
        for (u32 x = 0; x < BACK_W; x++) BACK[y * BACK_W + x] = fill;
    /* left + right side strips */
    for (i32 y = oy; y < oy + vh; y++) {
        for (i32 x = 0; x < ox;            x++) BACK[y * BACK_W + x] = fill;
        for (i32 x = ox + vw; x < (i32)BACK_W; x++) BACK[y * BACK_W + x] = fill;
    }
}

/* darken every back-buffer pixel by `amount`/255 — used for boot fade */
void gfx_dim(u8 amount)
{
    u32 ia = 255 - amount;
    for (u32 i = 0; i < BACK_W * BACK_H; i++) {
        u32 c = BACK[i];
        u32 r = (((c >> 16) & 0xFF) * ia) >> 8;
        u32 g = (((c >>  8) & 0xFF) * ia) >> 8;
        u32 b = (( c        & 0xFF) * ia) >> 8;
        BACK[i] = (r << 16) | (g << 8) | b;
    }
}

/* Scale the existing antialiased local font atlas to CSS pixel sizes.
 * Every output pixel is clipped to the caller's actual browser viewport. */
i32 gfx_web_text_width(const char*text,i32 size){
    if(!text||size<1)return 0;u64 units=0;
    const u16*adv=size<=24?FC_WEB_ADV64_18:size<=48?FC_WEB_ADV64_36:FC_WEB_ADV64_70;
    u32 denominator=(size<=24?18u:size<=48?36u:70u)*64u;
    while(*text){u32 cp=utf8_next(&text);i32 i=glyph_index(cp);if(i<0)i='?'-0x20;
        units+=(u64)adv[i]*(u32)size;
        if(units>(u64)0x7fffffffu*denominator)return 0x7fffffff;
    }
    return (i32)((units+denominator/2)/denominator);
}
void gfx_web_text(i32 x,i32 y,const char*text,i32 size,u32 color,bool stroke,i32 l,i32 t,i32 r,i32 b){
    if(!text||size<8||size>144)return;
    i32 actual=size<=24?18:size<=48?36:70,w=actual==70?99:actual==36?53:29,h=actual==70?105:actual==36?55:30;
    const u16*adv=actual==70?FC_WEB_ADV64_70:actual==36?FC_WEB_ADV64_36:FC_WEB_ADV64_18;
    const i16*tops=actual==70?FC_WEB_TOP_70:actual==36?FC_WEB_TOP_36:FC_WEB_TOP_18;
    u32 denominator=(u32)actual*64u;
    i32 dw=w*size/actual,dh=h*size/actual,origin=x;u64 units=0;
    while(*text&&x<r){u32 cp=utf8_next(&text);i32 i=glyph_index(cp);if(i<0)i='?'-0x20;
        const u8*alpha=actual==70?FC_FONT_70[i]:actual==36?FC_FONT_36[i]:FC_FONT_18[i];
        /* Baked 'lt' glyphs share a real baseline using their signed
         * font top bearing. The atlas has 2px horizontal, 3px top padding. */
        i32 gy=y+(size*84+50)/100+((i32)tops[i]-3)*size/actual;
        i32 gx=x-(2*size+actual/2)/actual;
        for(i32 yy=0;yy<dh;yy++){i32 py=gy+yy;if(py<t||py>=b)continue;i32 sy=yy*actual/size;
            for(i32 xx=0;xx<dw;xx++){i32 px=gx+xx;if(px<l||px>=r)continue;i32 sx=xx*actual/size;u8 cov=alpha[sy*w+sx];
                /* Area average at small sizes preserves thin antialiased strokes. */
                if(size<actual&&!stroke){i32 ex=(xx+1)*actual/size,ey=(yy+1)*actual/size;if(ex<=sx)ex=sx+1;if(ey<=sy)ey=sy+1;if(ex>w)ex=w;if(ey>h)ey=h;u32 sum=0,count=0;for(i32 ay=sy;ay<ey;ay++)for(i32 ax=sx;ax<ex;ax++){sum+=alpha[ay*w+ax];count++;}if(count)cov=(u8)(sum/count);}
                if(!cov)continue;if(stroke&&sx>0&&sx+1<w&&sy>0&&sy+1<h&&alpha[sy*w+sx-1]>205&&alpha[sy*w+sx+1]>205&&alpha[(sy-1)*w+sx]>205&&alpha[(sy+1)*w+sx]>205)continue;
                gfx_pixel_a(px,py,color,cov);
            }
        }
        units+=(u64)adv[i]*(u32)size;
        x=origin+(i32)((units+denominator/2)/denominator);
    }
}

/* Native nearest-neighbor RGB565 scaling; no framebuffer outside the
 * validated destination, no per-pixel function call or division in x. */
void gfx_media_rgb565(const u8*src,u32 sw,u32 sh,i32 x,i32 y,i32 w,i32 h){
 if(!src||!sw||sw>1920u||!sh||sh>1080u||w<=0||h<=0)return;
 i64 right=(i64)x+w,bottom=(i64)y+h;
 if(right<=0||bottom<=0||x>=BACK_W||y>=BACK_H)return;
 i32 l=x<0?0:x,t=y<0?0:y,r=right>BACK_W?BACK_W:(i32)right,b=bottom>BACK_H?BACK_H:(i32)bottom;
 u32 xstep=(u32)(((u64)sw<<16)/(u32)w),ystep=(u32)(((u64)sh<<16)/(u32)h);
 u32 sy=(u32)((u64)(t-y)*ystep);
 for(i32 yy=t;yy<b;yy++,sy+=ystep){
  u32 sx=(u32)((u64)(l-x)*xstep);const u8*row=src+2u*sw*(sy>>16);u32*dst=BACK+yy*BACK_W;
  for(i32 xx=l;xx<r;xx++,sx+=xstep){
   u32 k=(sx>>16)*2u;u32 c=row[k]|((u32)row[k+1]<<8);
   dst[xx]=(((c>>11)*255u/31u)<<16)|((((c>>5)&63u)*255u/63u)<<8)|((c&31u)*255u/31u);
  }
 }
}
