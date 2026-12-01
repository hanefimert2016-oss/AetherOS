/* =============================================================================
 *  FalconOS — first-boot installer wizard  (v5+)
 * -----------------------------------------------------------------------------
 *  The wizard runs once on cold boot, before the desktop comes up.  It walks
 *  the user through:
 *
 *      1. LANG       — Türkçe  /  English             (←/→  + Enter)
 *      2. THEME      — Açık (Lumen)  /  Koyu (Nox)    (←/→  + Enter)
 *      3. ACCENT     — Blue / Purple / Green / Pink / Graphite
 *      4. KEYBOARD   — TR-Q / TR-F / US-QWERTY        (saved in SET.kbd_layout)
 *      5. USER NAME  — type 0..23 chars, Enter to confirm
 *      6. PASSWORD   — type 0..23 chars, Enter to confirm (hashed via PBKDF2)
 *      7. MORE?      — add another user yes/no.  Up to FALCON_MAX_USERS.
 *                      First user created is automatically "default" (auto-
 *                      logged-in target on every cold boot).
 *
 *  When step 7 finishes we mark SET.installed = true and write the entire
 *  settings_t (including the user table) to LBA0 via diskdb_save() so the
 *  next boot skips the wizard entirely.
 * ============================================================================= */
#include "falcon.h"

typedef enum {
    INST_LANG = 0,
    INST_THEME,
    INST_ACCENT,
    INST_KBD,
    INST_WIFI,          /* optional wireless setup, never blocks offline use */
    INST_DISK,          /* FalconOS 1 — pick where to install the OS      */
    INST_USER_NAME,
    INST_USER_PASS,
    INST_USER_PASS2,    /* confirm password — must match step 6           */
    INST_USER_MORE,     /* "create another user?" — y/n                   */
    INST_DONE
} install_step_t;

static install_step_t g_step = INST_LANG;
static i32 g_choice = 0;
extern bool falcon_rtl8723be_detected(void);

/* The physical Wi-Fi backend is not operational yet. Read actual PCI
 * detection state, never populate synthetic access points or collect a
 * password that cannot be used. */
static bool installer_wifi_detected(void)
{
    if (falcon_rtl8723be_detected()) return true;
    for (u32 i=0;i<pci_inventory_count();i++)
        if ((pci_inventory_field(i,1)>>8)==0x0280u) return true;
    return false;
}
static void installer_wifi_skip(void)
{
    g_step = INST_DISK;
    /* Preserve the existing safe default: only the stamped companion disk
     * is automatically selected, otherwise a RAM-only session. */
    i32 companion = diskdb_companion_target();
    g_choice = companion>=0 ? companion : ata_probe_count();
}

static char g_uname[FALCON_NAME_BYTES];
static i32  g_uname_len = 0;
static char g_pwd[24];
static i32  g_pwd_len = 0;
static char g_pwd2[24];
static i32  g_pwd2_len = 0;
static bool g_pwd_mismatch = false;

static void buf_pop_utf8(char *buf, i32 *len)
{
    if (!buf || !len || *len <= 0) return;
    i32 i = *len - 1;
    while (i > 0 && (((u8)buf[i] & 0xC0u) == 0x80u)) i--;
    buf[i] = 0;
    *len = i;
}

static bool buf_append_key(char *buf, i32 *len, i32 cap, i32 key)
{
    char utf[4];
    i32 n = key_to_utf8(key, utf);
    if (n <= 0 || !buf || !len) return false;
    if (*len + n >= cap) return false;
    for (i32 i = 0; i < n; i++) buf[*len + i] = utf[i];
    *len += n;
    buf[*len] = 0;
    return true;
}

bool installer_is_done(void) { return g_step == INST_DONE; }

/* --------------------------------------------------------------------------- */
static void draw_card(i32 cx, i32 cy, i32 w, i32 h)
{
    i32 x = cx - w / 2, y = cy - h / 2;
    gfx_round_rect_a(x + 7, y + 12, w, h, 28, 0x0B2049u, 74);
    gfx_round_rect_a(x, y, w, h, 28, PAL_PANEL, 252);
    gfx_round_outline(x, y, w, h, 28, PAL_HAIRLINE);
}

static void draw_progress(i32 cx, i32 y, i32 active, i32 total)
{
    for (i32 i = 0; i < total; i++) {
        i32 dx = cx - (total - 1) * 15 + i * 30;
        u32 c = (i <= active) ? PAL_ACCENT : PAL_HAIRLINE;
        gfx_circle(dx, y, i == active ? 6 : 4, c);
    }
}

static void draw_choice_row(i32 y, const char *items[], i32 n, i32 sel)
{
    i32 W   = (i32)FB.width;
    i32 pad = 14;
    i32 pw  = 180;
    i32 row_w = n * pw + (n - 1) * pad;
    i32 x0 = (W - row_w) / 2;
    for (i32 i = 0; i < n; i++) {
        i32 px = x0 + i * (pw + pad);
        bool active = (i == sel);
        if (active) {
            gfx_round_rect_a(px - 3, y - 3, pw + 6, 56 + 6, 14, PAL_ACCENT, 60);
            gfx_round_rect(px, y, pw, 56, 12, PAL_ACCENT);
            gfx_text_centered(px + pw / 2, y + 20, items[i], 0xFFFFFF);
        } else {
            gfx_round_rect_a(px, y, pw, 56, 12, PAL_PANEL_DEEP, 240);
            gfx_round_outline(px, y, pw, 56, 12, PAL_HAIRLINE);
            gfx_text_centered(px + pw / 2, y + 20, items[i], PAL_TEXT_DIM);
        }
    }
}

static void mask_password(char *out, i32 n)
{
    for (i32 i = 0; i < n; i++) out[i] = '*';
    out[n] = 0;
}

/* --------------------------------------------------------------------------- */
void installer_render(u32 frame)
{
    /* One diagnostic marker per actual first-boot wizard transition.
     * QEMU debugcon 0xE9 is harmless without the emulator device. */
    static i32 last_reported = -1;
    if (last_reported != (i32)g_step) {
        static const char steps[] = "LTAKWDUPQOZ";
        static const char *const names[] = {"LANG","THEME","ACCENT","KBD","WIFI","DISK","NAME","PASS","PASS2","MORE","DONE"};
        const char *prefix="\nSETUP:";
        for (;*prefix;prefix++) outb(0xE9,(u8)*prefix);
        if ((u32)g_step < sizeof names/sizeof names[0]) {
            const char *name=names[g_step];
            for (;*name;name++) outb(0xE9,(u8)*name);
        }
        outb(0xE9,'\n');
        if ((u32)g_step < sizeof steps - 1u) outb(0xE9, (u8)steps[(i32)g_step]);
        last_reported = (i32)g_step;
    }
    gfx_gradient_v(0xE8F2FFu,0xCADDF8u);

    i32 W = (i32)FB.width;
    i32 H = (i32)FB.height;
    i32 cx = W / 2;
    i32 cy = H / 2;

    /* logo + title — the title uses the 16×32 headline font so the
     * setup wizard reads as a real OS install screen, not a debug ROM. */
    /* Contemporary Chromebook-inspired onboarding, not an OS debug UI. */
    /* Keep first-run keyboard latency low on software QEMU framebuffer. */
    gfx_round_rect_a(W-310,20,250,58,26,0xA6C9FFu,54);
    gfx_round_rect_a(34,H-125,240,55,24,0x8BC7F8u,48);
    gfx_round_rect(38,31,44,44,16,0x286BE5u);
    gfx_text_lg_centered(60,37,"F",0xFFFFFFu);
    gfx_text(101,46,"FalconOS  /  Welcome",0x1A3C70u);
    gfx_text(W-260,45,"FIRST RUN SETUP",0x55749Fu);
    gfx_text_lg_centered(cx,cy-266,"Make FalconOS yours",0x14396Du);
    gfx_text_centered(cx,cy-220,
        "Choose your preferences and prepare your own secure workspace.",0x6683AAu);
    draw_card(cx,cy,930,326);
    /* Safety: permanent storage is NEVER selected automatically. */

    const char *headline = "";
    const char *helptext = "";

    switch (g_step) {
        case INST_LANG: {
            headline = "Dilinizi seçin  —  Choose language";
            helptext   = "<-/-> değiştir / switch    Enter ile devam / continue";
            const char *items[2] = { "Turkçe", "English" };
            const u32 lang_dot[2] = {
                0xE30A17,   /* TR  red                                  */
                0x012169,   /* EN  navy                                 */
            };
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);
            draw_choice_row(cy - 40, items, 2, g_choice);
            /* paint a 6 px coloured pip on top of every tile          */
            i32 W = (i32)FB.width, pad = 14, pw = 180, n = 2;
            i32 row_w = n * pw + (n - 1) * pad;
            i32 x0 = (W - row_w) / 2;
            for (i32 i = 0; i < n; i++) {
                i32 px = x0 + i * (pw + pad);
                gfx_round_rect(px + 12, cy - 40 + 8, 8, 8, 4, lang_dot[i]);
            }
            gfx_text_centered(cx, cy + 76, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_THEME: {
            headline = T("Pick a theme",
                          "Bir tema seç");
            helptext = T("You can change this any time from Settings.",
                          "Ayarlardan istediğin zaman değiştirebilirsin.");
            /* 5 themes shipped in the box. Tile width is shrunk so all
             * five fit on a single row at FHD.                         */
            const char *items[THEME_COUNT] = {
                "Lumen", "Nox", "Liquid", "Nordic", "Rose Gold"
            };
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);
            i32 W = (i32)FB.width, pad = 10, pw = 130, n = THEME_COUNT;
            i32 row_w = n * pw + (n - 1) * pad;
            i32 x0 = (W - row_w) / 2;
            i32 y0 = cy - 40;
            const u32 swatch[THEME_COUNT] = {
                0xEAF0F8, 0x101418, 0xDDE9F4, 0xECEFF4, 0xFAF1EE
            };
            for (i32 i = 0; i < n; i++) {
                i32 px = x0 + i * (pw + pad);
                bool active = (i == g_choice);
                if (active) {
                    gfx_round_rect_a(px - 3, y0 - 3, pw + 6, 60 + 6, 14, PAL_ACCENT, 60);
                    gfx_round_rect(px, y0, pw, 60, 12, PAL_ACCENT);
                    gfx_text_centered(px + pw / 2, y0 + 22, items[i], 0xFFFFFF);
                } else {
                    gfx_round_rect_a(px, y0, pw, 60, 12, PAL_PANEL_DEEP, 240);
                    gfx_round_outline(px, y0, pw, 60, 12, PAL_HAIRLINE);
                    gfx_round_rect(px + 14, y0 + 22, 16, 16, 6, swatch[i]);
                    gfx_text(px + 38, y0 + 22, items[i], PAL_TEXT_DIM);
                }
            }
            gfx_text_centered(cx, cy + 76, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_ACCENT: {
            headline = T("Pick an accent color",
                          "Vurgu rengi seç");
            helptext = T("Used for buttons, badges and highlights.",
                          "Butonlar, rozetler ve vurgular için.");
            const char *items[5] = { "Blue", "Purple", "Green", "Pink", "Graphite" };
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);
            i32 pw = 130, pad = 10, n = 5;
            i32 row_w = n * pw + (n - 1) * pad;
            i32 x0 = cx - row_w / 2;
            i32 y0 = cy - 40;
            for (i32 i = 0; i < n; i++) {
                i32 px = x0 + i * (pw + pad);
                u32 sw[5] = { 0x3070FF, 0xA45EE5, 0x16B5A8, 0xE85D9C, 0x6E7884 };
                if (i == g_choice) {
                    gfx_round_rect_a(px - 3, y0 - 3, pw + 6, 60 + 6, 14, sw[i], 60);
                    gfx_round_rect(px, y0, pw, 60, 12, sw[i]);
                    gfx_text_centered(px + pw / 2, y0 + 22, items[i], 0xFFFFFF);
                } else {
                    gfx_round_rect_a(px, y0, pw, 60, 12, PAL_PANEL_DEEP, 240);
                    gfx_round_outline(px, y0, pw, 60, 12, PAL_HAIRLINE);
                    gfx_circle(px + 16, y0 + 30, 8, sw[i]);
                    gfx_text(px + 30, y0 + 22, items[i], PAL_TEXT_DIM);
                }
            }
            gfx_text_centered(cx, cy + 76, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_KBD: {
            headline = T("Choose your keyboard layout",
                          "Klavye düzenini seç");
            helptext = T("Used for typing in apps. Affects scancode -> char.",
                          "Uygulamada yazma için. Scancode -> karakter etkilenir.");
            const char *items[3] = { "TR-Q", "TR-F", "US-QWERTY" };
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);
            draw_choice_row(cy - 40, items, 3, g_choice);
            gfx_text_centered(cx, cy + 76, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_WIFI: {
            const bool rtl = falcon_rtl8723be_detected();
            const bool detected = installer_wifi_detected();
            gfx_text_lg_centered(cx, cy-136, T("Connect to Wi-Fi","Wi-Fi ağına bağlan"), PAL_TEXT);
            gfx_text_centered(cx, cy-99,
                T("An internet connection is optional for setup.",
                  "Kurulum için internet bağlantısı zorunlu değildir."), PAL_TEXT_DIM);
            i32 panel_w=650, panel_x=cx-panel_w/2, panel_y=cy-75;
            gfx_round_rect_a(panel_x,panel_y,panel_w,112,16,PAL_PANEL_DEEP,242);
            gfx_round_outline(panel_x,panel_y,panel_w,112,16,PAL_HAIRLINE);
            gfx_circle(panel_x+26,panel_y+27,6,COL_WARN);
            gfx_text(panel_x+45,panel_y+18,
                rtl ? T("Realtek RTL8723BE detected","Realtek RTL8723BE algılandı") :
                detected ? T("Wireless adapter detected","Kablosuz ağ kartı algılandı") :
                           T("No supported Wi-Fi adapter","Desteklenen Wi-Fi kartı bulunamadı"), PAL_TEXT);
            gfx_text(panel_x+45,panel_y+43,
                T("Wi-Fi driver is not ready. Network scanning is unavailable.",
                  "Wi-Fi sürücüsü hazır değil. Ağ taraması kullanılamıyor."),PAL_TEXT_DIM);
            gfx_round_rect(panel_x+45,panel_y+68,190,32,10,PAL_PANEL);
            gfx_round_outline(panel_x+45,panel_y+68,190,32,10,PAL_HAIRLINE);
            gfx_text_centered(panel_x+140,panel_y+77,T("Scan (unavailable)","Tara (kullanılamıyor)"),PAL_TEXT_FAINT);
            gfx_round_rect(cx-205,cy+56,410,48,14,PAL_ACCENT);
            gfx_text_centered(cx,cy+72,T("Continue without Wi-Fi [Enter]","Wi-Fi olmadan devam et [Enter]"),0xFFFFFF);
            gfx_text_centered(cx,cy+108,T("You can set up a connection later.","Bağlantıyı daha sonra ayarlayabilirsin."),PAL_TEXT_DIM);
            break;
        }
        case INST_DISK: {
            headline = T("Choose where to install FalconOS 1",
                          "FalconOS 1'i nereye kuralım?");
            helptext = T("Only dedicated FalconOS (MBR type FA) partitions are writable.",
                          "Yalnizca FalconOS'a ayrilmis (MBR FA) bolumlere yazilir.");
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);

            /* Each ATA drive + “güvenli çalıştırma” (no FalconFS persistence). */
            i32 n_ata    = ata_probe_count();
            i32 n_total  = n_ata + 1;            /* +1 = güvenli slot   */
            if (g_choice >= n_total) g_choice = n_total - 1;

            i32 row_h = 60, gap = 10;
            i32 list_h = n_total * row_h + (n_total - 1) * gap;
            i32 y0 = cy - list_h / 2;

            for (i32 i = 0; i < n_total; i++) {
                i32 yy   = y0 + i * (row_h + gap);
                i32 rw   = 620;
                i32 rx   = cx - rw / 2;
                bool act = (i == g_choice);
                if (act) {
                    gfx_round_rect_a(rx - 3, yy - 3, rw + 6, row_h + 6, 14,
                                     PAL_ACCENT, 60);
                    gfx_round_rect (rx, yy, rw, row_h, 12, PAL_ACCENT);
                } else {
                    gfx_round_rect_a(rx, yy, rw, row_h, 12, PAL_PANEL_DEEP, 240);
                    gfx_round_outline(rx, yy, rw, row_h, 12, PAL_HAIRLINE);
                }

                /* HDD glyph (left edge) */
                u32 ic_col = act ? 0xFFFFFF : PAL_TEXT_DIM;
                i32 ix = rx + 16, iy = yy + row_h / 2 - 10;
                gfx_round_rect(ix, iy, 28, 20, 4, ic_col);
                gfx_round_rect(ix + 4, iy + 4, 20, 12, 2, act ? PAL_ACCENT : PAL_PANEL);
                gfx_circle(ix + 22, iy + 14, 2, act ? PAL_ACCENT : PAL_PANEL);

                /* Last entry = güvenli çalıştırma (diskdb_save disabled).   */
                u32 title_c = act ? 0xFFFFFF : PAL_TEXT;
                u32 sub_c   = act ? 0xC8DBFF : PAL_TEXT_DIM;
                if (i < n_ata) {
                    char title[80]; k_strcpy(title, T("Disk ", "Disk "));
                    char num[8]; k_itoa((u32)i, num, 10); k_strcat(title, num);
                    k_strcat(title, "  -  ");
                    k_strcat(title, ata_model(i));

                    char sub[80];
                    /* sectors * 512 / 1024 / 1024 = MiB */
                    u64 sect = ata_sectors(i);
                    u32 mib  = (u32)((sect * 512ull) >> 20);
                    if (mib >= 1024) {
                        u32 gib_x10 = (mib * 10) / 1024;
                        char b[8]; k_itoa(gib_x10 / 10, b, 10);
                        k_strcpy(sub, b);
                        k_strcat(sub, ".");
                        k_itoa(gib_x10 % 10, b, 10); k_strcat(sub, b);
                        k_strcat(sub, " GiB");
                    } else {
                        char b[8]; k_itoa(mib, b, 10);
                        k_strcpy(sub, b); k_strcat(sub, " MiB");
                    }
                    k_strcat(sub, diskdb_target_available(i)
                        ? T(" | FalconOS partition: READY", " | FalconOS bolumu: HAZIR")
                        : T(" | NO dedicated partition", " | FalconOS bolumu YOK"));
                    gfx_text(rx + 56, yy + 14, title, title_c);
                    gfx_text(rx + 56, yy + 36, sub,   sub_c);
                } else {
                    gfx_text(rx + 56, yy + 14,
                             T("Secure session  —  no FalconFS write to ATA",
                               "Güvenli oturum  —  ATA'ya FalconFS yazılmaz"),
                             title_c);
                    gfx_text(rx + 56, yy + 36,
                             T("Try changes without leaving data on removable media.",
                               "Kalıcı veri yazmadan dene — USB çıkarinca iz kalmaz (oturumluk)."),
                             sub_c);
                }
            }
            gfx_text_centered(cx, cy + list_h / 2 + 24, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_USER_NAME: {
            headline = T("Create your account",
                          "Hesabını oluştur");
            char hbuf[64]; k_strcpy(hbuf, T("User ", "Kullanıcı "));
            char num[8]; k_itoa((u32)(SET.user_count + 1), num, 10); k_strcat(hbuf, num);
            k_strcat(hbuf, T(" of up to 8.   Type a name, Enter to continue.",
                              "/8.   Bir ad yaz, Enter ile devam."));
            helptext = hbuf;
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);

            i32 fw = 420, fh = 56;
            i32 fx = cx - fw / 2, fy = cy - 28;
            gfx_round_rect_a(fx, fy, fw, fh, 14, PAL_PANEL, 240);
            gfx_round_outline(fx, fy, fw, fh, 14, PAL_ACCENT);
            gfx_text(fx + 16, fy + 20, g_uname, PAL_TEXT);
            i32 caret_x = fx + 16 + gfx_text_width(g_uname);
            if ((frame / 30) & 1) gfx_rect(caret_x, fy + 16, 2, 22, PAL_ACCENT);

            gfx_text_centered(cx, cy + 76, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_USER_PASS: {
            headline = T("Set a password",
                          "Bir parola belirle");
            helptext = T("Step 1 of 2.  You'll confirm this on the next screen.",
                          "Adim 1/2.  Sonraki ekranda tekrar yazacaksin.");
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);

            char who[40]; k_strcpy(who, T("User: ", "Kullanıcı: "));
            k_strcat(who, g_uname);
            gfx_text_centered(cx, cy - 78, who, PAL_TEXT_DIM);

            i32 fw = 420, fh = 56;
            i32 fx = cx - fw / 2, fy = cy - 18;
            gfx_round_rect_a(fx, fy, fw, fh, 14, PAL_PANEL, 240);
            gfx_round_outline(fx, fy, fw, fh, 14, PAL_ACCENT);
            char masked[24]; mask_password(masked, g_pwd_len);
            gfx_text(fx + 16, fy + 20, masked, PAL_TEXT);
            i32 caret_x = fx + 16 + gfx_text_width(masked);
            if ((frame / 30) & 1) gfx_rect(caret_x, fy + 16, 2, 22, PAL_ACCENT);

            /* Strength meter — three pips that light up as the password
             * gets longer/more diverse. Empty pwd = 0 pips (allowed but
             * dimmed warning); 12+ chars w/ mixed classes = 3 pips.    */
            g_pwd[g_pwd_len] = 0;
            i32 strength = password_strength(g_pwd);
            i32 sx = fx + fw - 90, sy = fy + 22;
            for (i32 i = 0; i < 3; i++) {
                u32 c = (i < strength) ? COL_OK : PAL_HAIRLINE;
                if (strength == 1 && i == 0) c = COL_WARN;
                if (strength == 2 && i <  2) c = COL_OK;
                gfx_round_rect(sx + i * 22, sy, 16, 12, 5, c);
            }
            const char *strength_label;
            switch (strength) {
                case 0: strength_label = TX("(empty)", "(boş)",
                                             "(leer)", "(vide)", "(vacio)"); break;
                case 1: strength_label = TX("Weak", "Zayif",
                                             "Schwach","Faible","Debil"); break;
                case 2: strength_label = TX("OK",   "İyi",
                                             "OK",  "OK",     "OK"); break;
                default:strength_label = TX("Strong","Guclu",
                                             "Stark","Forte", "Fuerte"); break;
            }
            gfx_text(sx, sy + 16, strength_label,
                     strength >= 2 ? COL_OK :
                     strength == 1 ? COL_WARN : PAL_TEXT_FAINT);

            gfx_text_centered(cx, cy + 76, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_USER_PASS2: {
            headline = T("Confirm your password",
                          "Parolanı onayla");
            helptext = g_pwd_mismatch
                ? T("Passwords did not match. Try again.",
                    "Parolalar eslesmedi. Tekrar dene.")
                : T("Step 2 of 2.  Type the same password again.",
                    "Adim 2/2.  Ayni parolayi tekrar yaz.");
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);

            char who[40]; k_strcpy(who, T("User: ", "Kullanıcı: "));
            k_strcat(who, g_uname);
            gfx_text_centered(cx, cy - 78, who, PAL_TEXT_DIM);

            i32 fw = 420, fh = 56;
            i32 fx = cx - fw / 2, fy = cy - 18;
            gfx_round_rect_a(fx, fy, fw, fh, 14, PAL_PANEL, 240);
            u32 outline = g_pwd_mismatch ? COL_ERR : PAL_ACCENT;
            gfx_round_outline(fx, fy, fw, fh, 14, outline);
            char masked[24]; mask_password(masked, g_pwd2_len);
            gfx_text(fx + 16, fy + 20, masked, PAL_TEXT);
            i32 caret_x = fx + 16 + gfx_text_width(masked);
            if ((frame / 30) & 1) gfx_rect(caret_x, fy + 16, 2, 22, outline);

            /* live match indicator — green check when prefixes agree */
            if (g_pwd2_len > 0) {
                bool prefix_ok = (g_pwd2_len <= g_pwd_len);
                for (i32 i = 0; i < g_pwd2_len && prefix_ok; i++)
                    if (g_pwd[i] != g_pwd2[i]) prefix_ok = false;
                u32 col = prefix_ok ? COL_OK : COL_ERR;
                const char *lab = prefix_ok
                    ? T("matches", "esit")
                    : T("does not match", "eslesmiyor");
                gfx_text(fx + fw - 130, fy + 20, lab, col);
            }

            gfx_text_centered(cx, cy + 76, helptext,
                              g_pwd_mismatch ? COL_ERR : PAL_TEXT_DIM);
            break;
        }
        case INST_USER_MORE: {
            char hbuf[80];
            k_strcpy(hbuf, T("Add another user?  ", "Baska kullanıcı ekle?  "));
            char num[8]; k_itoa((u32)SET.user_count, num, 10); k_strcat(hbuf, num);
            k_strcat(hbuf, "/8");
            headline = hbuf;
            helptext = T("No is recommended. Add users later from Settings.",
                          "Varsayilan Hayir. Diger hesaplar sonra eklenebilir.");
            const char *items[2] = {
                T("Yes, add another", "Evet, ekle"),
                T("No, finish setup", "Hayır, bitir")
            };
            gfx_text_centered(cx, cy - 100, headline, PAL_TEXT);
            draw_choice_row(cy - 40, items, 2, g_choice);
            gfx_text_centered(cx, cy + 76, helptext, PAL_TEXT_DIM);
            break;
        }
        case INST_DONE: break;
    }

    /* visual progress includes the optional Wi-Fi step. */
    i32 step_idx = (i32)g_step;
    if (step_idx >= INST_DONE) step_idx = INST_DONE-1;
    draw_progress(cx, cy + 132, step_idx, INST_DONE);
    char progress[20],n[8];
    k_strcpy(progress,"STEP ");
    k_itoa((u32)step_idx+1u,n,10);k_strcat(progress,n);
    k_strcat(progress," OF ");
    k_itoa((u32)INST_DONE,n,10); k_strcat(progress,n);
    gfx_text_centered(cx,cy+179,progress,0x5578A6u);
    gfx_round_rect(cx-101,cy+199,202,5,4,0xC4D7F3u);
    gfx_round_rect(cx-101,cy+199,(step_idx+1)*202/INST_DONE,5,4,0x2E78EFu);
    if (g_step != INST_WIFI) {
        gfx_round_rect(cx+287,cy+95,143,43,16,0x2E72E7u);
        gfx_text_centered(cx+358,cy+108,T("Next  [Enter]","Ileri [Enter]"),0xFFFFFFu);
    }
    gfx_text_centered(cx,H-32,
        "FalconOS  |  No automatic partition formatting  |  QEMU first",
        0x516D93u);
    /* Mouse input works alongside the existing keyboard setup flow. */
    if(mouse_peek_click()){
        i32 mx,my;bool pressed;mouse_get(&mx,&my,&pressed);(void)pressed;
        if(g_step==INST_WIFI){
            (void)mouse_consume_click();
            if(mx>=cx-205&&mx<cx+205&&my>=cy+56&&my<cy+104)
                installer_input(KEY_ENTER);
        } else if(mx>=cx+287&&mx<cx+430&&my>=cy+95&&my<cy+138){
            (void)mouse_consume_click();
            installer_input(KEY_ENTER);
        } else if(g_step==INST_LANG||g_step==INST_KBD||
                  g_step==INST_USER_MORE){
            i32 count=g_step==INST_LANG?2:g_step==INST_KBD?3:2;
            i32 row_w=count*180+(count-1)*14;
            i32 x0=(W-row_w)/2;
            if(my>=cy-40&&my<cy+16){
                for(i32 i=0;i<count;i++){
                    if(mx>=x0+i*194&&mx<x0+i*194+180){
                        (void)mouse_consume_click();
                        g_choice=i;break;
                    }
                }
            }
        }
    }
}

/* --------------------------------------------------------------------------- */
static void commit_user(void)
{
    g_uname[g_uname_len] = 0;
    g_pwd[g_pwd_len]     = 0;
    if (g_uname_len == 0) k_strcpy(g_uname, "User");

    /* per-user accent: cycle through accents for visual variety              */
    accent_t acc = (accent_t)((SET.user_count) % ACC_COUNT);
    users_add(g_uname, g_pwd, acc);

    /* Mirror first user into legacy SET.owner so any v5-era code that
     * still references SET.owner keeps showing the right name. We
     * deliberately do NOT mirror the password — auth always goes
     * through users_verify() against the PBKDF2 hash, and copying the
     * plaintext into SET.password leaves it on disk too.              */
    if (SET.user_count == 1) {
        k_strcpy(SET.owner, g_uname);
    }
    /* Wipe the legacy field if anything earlier touched it.            */
    k_explicit_bzero(SET.password, sizeof SET.password);

    /* Wipe the local capture buffers so the plaintext password doesn't
     * linger in BSS for the rest of the boot.                          */
    k_explicit_bzero(g_uname, sizeof g_uname); g_uname_len = 0;
    k_explicit_bzero(g_pwd,   sizeof g_pwd);   g_pwd_len   = 0;
}

void installer_input(i32 key)
{
    if (g_step == INST_DONE) return;
    if (g_step == INST_WIFI) {
        if (key == KEY_ENTER || key == KEY_ESC) installer_wifi_skip();
        return;
    }

    /* horizontal-choice steps -------------------------------------------- */
    if (g_step == INST_LANG  || g_step == INST_THEME  ||
        g_step == INST_ACCENT|| g_step == INST_KBD    ||
        g_step == INST_DISK  || g_step == INST_USER_MORE) {
        i32 max;
        switch (g_step) {
            case INST_LANG:     max = 2; break;  /* TR + EN only */
            case INST_THEME:    max = THEME_COUNT; break;
            case INST_ACCENT:   max = 5; break;
            case INST_KBD:      max = 3; break;
            case INST_DISK:     max = ata_probe_count() + 1; break; /* güvenli */
            case INST_USER_MORE:max = 2; break;
            default:            max = 2; break;
        }
        /* Disk picker is a vertical list: Up/Down also navigate.    */
        if (g_step == INST_DISK) {
            if (key == KEY_UP)    { if (--g_choice < 0)    g_choice = max - 1; return; }
            if (key == KEY_DOWN)  { if (++g_choice >= max) g_choice = 0;       return; }
        }
        if (key == KEY_LEFT)  { if (--g_choice < 0)    g_choice = max - 1; return; }
        if (key == KEY_RIGHT) { if (++g_choice >= max) g_choice = 0;       return; }
        if (key == KEY_ENTER) {
            switch (g_step) {
                case INST_LANG:
                    SET.lang = (lang_t)g_choice;
                    /* default keyboard heuristic — only TR users want
                     * a TR layout; everyone else gets US-QWERTY.       */
                    if (SET.lang == LANG_TR) SET.kbd_layout = KBD_TR_Q;
                    else                     SET.kbd_layout = KBD_US;
                    g_step = INST_THEME;   g_choice = SET.theme;        return;
                case INST_THEME:
                    SET.theme = (theme_t)g_choice;
                    g_step = INST_ACCENT;  g_choice = SET.accent;       return;
                case INST_ACCENT:
                    SET.accent = (accent_t)g_choice;
                    g_step = INST_KBD;     g_choice = SET.kbd_layout;   return;
                case INST_KBD:
                    SET.kbd_layout = (kbd_layout_t)g_choice;
                    g_step = INST_WIFI;
                    g_choice = 0;
                    return;
                case INST_DISK: {
                    i32 n_ata = ata_probe_count();
                    /* Never select an ordinary Windows/Linux disk or a missing partition. */
                    if (g_choice < n_ata && !diskdb_target_available(g_choice))
                        return;
                    SET.install_disk = (g_choice < n_ata) ? g_choice : -1;
                    g_step = INST_USER_NAME; g_choice = 0;
                    return;
                }
                case INST_USER_MORE:
                    if (g_choice == 0 && SET.user_count < FALCON_MAX_USERS) {
                        g_step = INST_USER_NAME; g_choice = 0;
                    } else {
                        SET.installed   = true;
                        SET.active_user = SET.default_user;
                        diskdb_save();             /* persist everything    */
                        g_step = INST_DONE;
                    }
                    return;
                default: return;
            }
        }
        return;
    }

    /* text-input steps ----------------------------------------------------- */
    if (g_step == INST_USER_NAME) {
        if (key == KEY_BACKSPACE) { buf_pop_utf8(g_uname, &g_uname_len); return; }
        if (key == KEY_ENTER) {
            g_uname[g_uname_len] = 0;
            /* Validate username: must have at least one letter/number/symbol */
            bool has_letter = false, has_num = false, has_symbol = false;
            for (i32 i = 0; g_uname[i]; i++) {
                u8 c = (u8)g_uname[i];
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0))
                    has_letter = true;
                else if (c >= '0' && c <= '9')
                    has_num = true;
                else if (c == '_' || c == '-' || c == '.' || c == '@')
                    has_symbol = true;
            }
            if (!has_letter && !has_num && !has_symbol) {
                /* Invalid username - show warning by clearing and staying */
                g_uname_len = 0;
                return;
            }
            g_step = INST_USER_PASS;
            return;
        }
        (void)buf_append_key(g_uname, &g_uname_len, FALCON_NAME_BYTES, key);
        return;
    }
    if (g_step == INST_USER_PASS) {
        if (key == KEY_BACKSPACE) { buf_pop_utf8(g_pwd, &g_pwd_len); return; }
        if (key == KEY_ENTER) {
            g_pwd[g_pwd_len] = 0;
            /* Move to confirmation step instead of committing.        */
            g_pwd2_len = 0;
            g_pwd2[0]  = 0;
            g_pwd_mismatch = false;
            g_step = INST_USER_PASS2;
            return;
        }
        (void)buf_append_key(g_pwd, &g_pwd_len, 24, key);
        return;
    }
    if (g_step == INST_USER_PASS2) {
        if (key == KEY_BACKSPACE) { buf_pop_utf8(g_pwd2, &g_pwd2_len); return; }
        if (key == KEY_ENTER) {
            g_pwd2[g_pwd2_len] = 0;
            bool match = (g_pwd_len == g_pwd2_len);
            for (i32 i = 0; i < g_pwd_len && match; i++)
                if (g_pwd[i] != g_pwd2[i]) match = false;
            if (!match) {
                /* mismatch — wipe both buffers and bounce back to the
                 * original password step with a red error banner.    */
                g_pwd_mismatch = true;
                k_explicit_bzero(g_pwd,  sizeof g_pwd);  g_pwd_len  = 0;
                k_explicit_bzero(g_pwd2, sizeof g_pwd2); g_pwd2_len = 0;
                g_step = INST_USER_PASS;
                return;
            }
            /* match — wipe the confirm buffer and commit.            */
            k_explicit_bzero(g_pwd2, sizeof g_pwd2); g_pwd2_len = 0;
            g_pwd_mismatch = false;
            commit_user();
            if (SET.user_count >= FALCON_MAX_USERS) {
                SET.installed   = true;
                SET.active_user = SET.default_user;
                diskdb_save();
                g_step = INST_DONE;
            } else {
                g_step = INST_USER_MORE;
                g_choice = 1;  /* default: NO second user; can choose Yes */
            }
            return;
        }
        (void)buf_append_key(g_pwd2, &g_pwd2_len, 24, key);
        return;
    }
}
