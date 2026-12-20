/* Resources: what a program asks USER32 for by number.
 *
 * A Windows program keeps its menu, its accelerators, its dialogs and its
 * strings in a .rc, which the toolchain compiles into the binary; it then
 * asks for them back with LoadMenu, LoadAccelerators, DialogBox and
 * LoadString. Off Windows there is no binary to carry them, so the build
 * compiles the script with `zig rc` -- the same compiler the Windows build
 * uses -- and links the resulting .res in as bytes, which this reads.
 *
 * Reading the .res rather than the .rc is what makes this small: inside one,
 * a menu is the MENUITEMTEMPLATE tree LoadMenuIndirect takes, an accelerator
 * table is the ACCELTABLEENTRY rows CreateAcceleratorTable takes, a dialog is
 * the DLGTEMPLATE DialogBoxIndirectParam takes, and a string block is sixteen
 * counted UTF-16 strings. So each Load* here is a walk to the right entry and
 * a hand-over to the call the library already has -- which is what Windows
 * does behind the same names.
 *
 * A program with no resource script links the empty data below, every Load*
 * answers with nothing, and none of it costs anything.
 */

#include <stdlib.h>
#include <string.h>

#include "ween_internal.h"

#include <stdint.h>

/* What the build embedded, if anything: defined weakly and empty in
 * resource_none.c, and replaced by the real thing when a program links a
 * compiled .res. */
extern const unsigned char ween_app_resource_data[];
extern const unsigned int ween_app_resource_len;

/* Resource types, by the numbers winuser.h gives them. */
#define WEEN_RT_BITMAP 2
#define WEEN_RT_ICON 3
#define WEEN_RT_MENU 4
#define WEEN_RT_DIALOG 5
#define WEEN_RT_STRING 6
#define WEEN_RT_ACCELERATOR 9
#define WEEN_RT_GROUP_ICON 14

/* ---- walking a .res ------------------------------------------------------ */

/* Every entry is: two sizes, a type, a name, five more words of housekeeping,
 * then the data -- and each entry starts on a four-byte boundary. Type and
 * name are either 0xFFFF followed by a number, or a zero-terminated UTF-16
 * string, which is how a script that names a resource -- or gives it a type
 * of its own, `GRIDDATA` say -- stores that name. */
typedef struct {
    const unsigned char *p; /* where the next entry starts */
    const unsigned char *end;
} res_walk;

static unsigned rd16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned rd32(const unsigned char *p)
{
    return rd16(p) | (rd16(p + 2) << 16);
}

/* What a caller asks for, as a type or as a name: a number, or a string in
 * either of the two encodings the A and W calls take. */
typedef struct {
    int num;                  /* >= 0: the number */
    const char *a;            /* or the name in bytes */
    const WCHAR *w;           /* or in UTF-16 */
} res_key;

static res_key key_num(int num)
{
    res_key k = { num, NULL, NULL };
    return k;
}

/* MAKEINTRESOURCE smuggles a number in a pointer whose high bits are clear;
 * anything else is a string, and a string "#123" means the number 123 --
 * FindResource's rule, so that a name read from somewhere can still say a
 * number. */
static res_key key_a(LPCSTR name)
{
    res_key k = { -1, NULL, NULL };
    if (((uintptr_t)name >> 16) == 0) {
        k.num = (int)(uintptr_t)name;
    } else if (name[0] == '#') {
        k.num = atoi(name + 1);
    } else {
        k.a = name;
    }
    return k;
}

static res_key key_w(const WCHAR *name)
{
    res_key k = { -1, NULL, NULL };
    if (((uintptr_t)name >> 16) == 0) {
        k.num = (int)(uintptr_t)name;
    } else if (name[0] == '#') {
        int n = 0;
        for (const WCHAR *c = name + 1; *c >= '0' && *c <= '9'; c++)
            n = n * 10 + (*c - '0');
        k.num = n;
    } else {
        k.w = name;
    }
    return k;
}

static unsigned fold(unsigned c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* Step over a type or a name, saying whether it is the one asked for.
 * Names compare without regard to case, as FindResource compares them --
 * and as they have to, since the compiler writes them in capitals. */
static int res_ident_is(const unsigned char **p, const unsigned char *end,
                        const res_key *k)
{
    int match;
    if (*p + 2 > end)
        return 0;
    if (rd16(*p) == 0xFFFF) {
        if (*p + 4 > end)
            return 0;
        match = k->num >= 0 && (int)rd16(*p + 2) == k->num;
        *p += 4;
        return match;
    }
    match = k->num < 0;
    for (int i = 0;; i++) {
        unsigned c, want;
        if (*p + 2 > end)
            return 0;
        c = rd16(*p);
        *p += 2;
        if (match) {
            want = k->a ? (unsigned char)k->a[i] : k->w ? k->w[i] : 0;
            if (fold(c) != fold(want))
                match = 0;
        }
        if (!c)
            break;
    }
    return match;
}

/* The entry of this type and name, or NULL: a pointer to its header, where
 * its sizes are, and from which res_data finds the data.
 *
 * The sizes come out of the file, so every one of them is checked against
 * what is left rather than added to a pointer first: a truncated or
 * malformed .res would otherwise walk past the end, or -- with a size near
 * the top of its range -- wrap and walk backwards for ever. Nothing here
 * trusts the file further than the room it can prove it has. */
static const unsigned char *res_entry(const res_key *type, const res_key *name)
{
    const unsigned char *p = ween_app_resource_data;
    const unsigned char *end = p + ween_app_resource_len;
    while ((size_t)(end - p) >= 8) {
        size_t left = (size_t)(end - p);
        unsigned data_size = rd32(p);
        unsigned head_size = rd32(p + 4);
        size_t step;
        const unsigned char *q = p + 8;
        if (head_size < 8 || head_size > left)
            return NULL;
        int t = res_ident_is(&q, end, type);
        int n = res_ident_is(&q, end, name);
        if (t && n && data_size <= left - head_size)
            return p;
        /* both sizes are rounded up to the next four bytes, and a step that
         * does not move forward -- or does not fit -- ends the walk rather
         * than repeating it */
        if (data_size > (unsigned)-1 - head_size - 3)
            return NULL;
        step = ((size_t)head_size + data_size + 3) & ~(size_t)3;
        if (step == 0 || step > left)
            return NULL;
        p += step;
    }
    return NULL;
}

/* An entry's data and its size. */
static const unsigned char *res_data(const unsigned char *entry, unsigned *size)
{
    if (size)
        *size = rd32(entry);
    return entry + rd32(entry + 4);
}

/* The data of the first entry of this type and number, or NULL. */
static const unsigned char *res_find(int type, int name, unsigned *size)
{
    res_key t = key_num(type), n = key_num(name);
    const unsigned char *e = res_entry(&t, &n);
    return e ? res_data(e, size) : NULL;
}

/* A resource name is either a string or a number smuggled in a pointer,
 * which is what MAKEINTRESOURCE does. The calls below that predate
 * FindResource take numbers only: the programs they serve all use them. */
static int res_number(LPCSTR name, int *ok)
{
    *ok = name && ((uintptr_t)name >> 16) == 0;
    return *ok ? (int)(uintptr_t)name : 0;
}

/* ---- FindResource and the three calls after it ---------------------------
 *
 * The handle FindResource gives is the entry itself, and the one
 * LoadResource gives is its data: the bytes are in the program already, so
 * there is nothing to load, lock or free, which is also true on Windows,
 * where LockResource has been a cast since 32-bit Windows. */

static HRSRC find_resource(const res_key *name, const res_key *type)
{
    if ((name->num < 0 && !name->a && !name->w) ||
        (type->num < 0 && !type->a && !type->w))
        return NULL;
    return (HRSRC)res_entry(type, name);
}

HRSRC FindResourceA(HMODULE module, LPCSTR name, LPCSTR type)
{
    res_key n, t;
    (void)module;
    if (!name || !type)
        return NULL;
    n = key_a(name);
    t = key_a(type);
    return find_resource(&n, &t);
}

HRSRC FindResourceW(HMODULE module, LPCWSTR name, LPCWSTR type)
{
    res_key n, t;
    (void)module;
    if (!name || !type)
        return NULL;
    n = key_w(name);
    t = key_w(type);
    return find_resource(&n, &t);
}

HGLOBAL LoadResource(HMODULE module, HRSRC res)
{
    (void)module;
    return res ? (HGLOBAL)res_data((const unsigned char *)res, NULL) : NULL;
}

LPVOID LockResource(HGLOBAL data)
{
    return data;
}

DWORD SizeofResource(HMODULE module, HRSRC res)
{
    (void)module;
    return res ? (DWORD)rd32((const unsigned char *)res) : 0;
}

BOOL FreeResource(HGLOBAL data)
{
    (void)data;
    return FALSE; /* what Windows answers: there was nothing to free */
}

/* ---- what the words in a .res are made of -------------------------------- */

/* UTF-16 to the bytes the A-API talks in, code page 1252. What a resource
 * script holds is text a person typed; anything 1252 cannot spell becomes a
 * question mark, as WideCharToMultiByte makes it. */
static void wide_to_ansi(const unsigned char *w, int chars, char *out, int max)
{
    int n = 0;
    for (int i = 0; i < chars && n + 1 < max; i++) {
        int b = ween_ansi_byte((uint16_t)rd16(w + i * 2));
        out[n++] = (char)(b >= 0 ? b : '?');
    }
    if (max > 0)
        out[n] = 0;
}

/* A zero-terminated UTF-16 string: its length in characters, and past it. */
static int wide_len(const unsigned char *w, const unsigned char *end)
{
    int n = 0;
    while (w + 2 <= end && rd16(w) != 0) {
        w += 2;
        n++;
    }
    return n;
}

/* ---- the calls a program makes -------------------------------------------- */

/* Sixteen strings to a block, the block numbered id/16 + 1 and the string
 * sitting at id%16 inside it, each one a count and that many characters.
 * That is how a string table is stored, and why LoadString takes a number
 * rather than a name. */
int LoadStringA(HINSTANCE inst, UINT id, LPSTR buf, int max)
{
    unsigned size = 0;
    const unsigned char *p, *end;
    (void)inst;
    if (!buf || max <= 0)
        return 0;
    buf[0] = 0;
    p = res_find(WEEN_RT_STRING, (int)(id / 16) + 1, &size);
    if (!p)
        return 0;
    end = p + size;
    for (unsigned i = 0; i < 16; i++) {
        unsigned chars;
        if (p + 2 > end)
            return 0;
        chars = rd16(p);
        p += 2;
        if (i == (id % 16)) {
            if (p + chars * 2 > end)
                return 0;
            wide_to_ansi(p, (int)chars, buf, max);
            return (int)strlen(buf);
        }
        p += chars * 2;
    }
    return 0;
}

/* The same string as it is stored, in UTF-16. With max 0, buf receives a
 * pointer to the string inside the resources, which is not terminated, and
 * the answer is its length. */
int LoadStringW(HINSTANCE inst, UINT id, LPWSTR buf, int max)
{
    unsigned size = 0;
    const unsigned char *p, *end;
    (void)inst;
    if (!buf)
        return 0;
    if (max > 0)
        buf[0] = 0;
    p = res_find(WEEN_RT_STRING, (int)(id / 16) + 1, &size);
    if (!p)
        return 0;
    end = p + size;
    for (unsigned i = 0; i < 16; i++) {
        unsigned chars;
        if (p + 2 > end)
            return 0;
        chars = rd16(p);
        p += 2;
        if (i == (id % 16)) {
            if (p + chars * 2 > end)
                return 0;
            if (max == 0) {
                *(const unsigned char **)(void *)buf = p;
                return (int)chars;
            }
            if ((int)chars > max - 1)
                chars = (unsigned)(max - 1);
            for (unsigned k = 0; k < chars; k++)
                buf[k] = (WCHAR)rd16(p + 2 * k);
            buf[chars] = 0;
            return (int)chars;
        }
        p += chars * 2;
    }
    return 0;
}

/* A menu template: a two-word header, then items. An item is its flags, its
 * id unless it opens a popup, and its text; MF_END closes the level it is
 * on. Built here through CreateMenu and AppendMenu, so a menu out of a
 * script and one an application builds by hand are the same menu after. */
#define MFR_END 0x0080
#define MFR_POPUP 0x0010

static const unsigned char *menu_level(HMENU into, const unsigned char *p,
                                       const unsigned char *end, int depth)
{
    WCHAR text[256]; /* UTF-16, as the template has it and the menu keeps it */
    while (p + 2 <= end) {
        unsigned flags = rd16(p);
        unsigned id = 0;
        int chars;
        p += 2;
        if (!(flags & MFR_POPUP)) {
            if (p + 2 > end)
                return end;
            id = rd16(p);
            p += 2;
        }
        chars = wide_len(p, end);
        for (int k = 0; k < chars && k < 255; k++)
            text[k] = (WCHAR)rd16(p + 2 * k);
        text[chars < 255 ? chars : 255] = 0;
        p += (chars + 1) * 2;
        if (flags & MFR_POPUP) {
            HMENU sub = CreatePopupMenu();
            if (sub && depth < 8) {
                AppendMenuW(into, MF_POPUP, (UINT_PTR)sub, text);
                p = menu_level(sub, p, end, depth + 1);
            }
        } else {
            /* A separator is an item with no text, no id and no flags --
             * which is all `rc` writes for MENUITEM SEPARATOR, the name
             * being nowhere in the file. AppendMenu wants MF_SEPARATOR, and
             * without it the line came through as an empty row: a gap in
             * the menu with no groove drawn in it. */
            unsigned mf = flags & ~(unsigned)MFR_END;
            if (!chars && !id)
                mf |= MF_SEPARATOR;
            AppendMenuW(into, mf, (UINT_PTR)id, chars ? text : NULL);
        }
        if (flags & MFR_END)
            break;
    }
    return p;
}

/* A template an application hands over itself. There is no length with it --
 * win32 takes the same template on the same terms and reads until the last
 * item says it is the last -- so the walk is bounded by a size no smaller
 * than any real menu rather than by anything the caller said. The path that
 * reads our own bytes is LoadMenuA below, and that one knows the real size
 * and passes it. */
HMENU LoadMenuIndirectA(const void *tmpl)
{
    const unsigned char *p = tmpl;
    HMENU menu;
    if (!p)
        return NULL;
    menu = CreateMenu();
    if (!menu)
        return NULL;
    /* MENUHEADER: a version and the length of what follows it, both zero for
     * the plain kind, which is the only kind rc writes for a MENU. */
    menu_level(menu, p + 4 + rd16(p + 2), p + 0x10000, 0);
    return menu;
}

HMENU LoadMenuA(HINSTANCE inst, LPCSTR name)
{
    unsigned size = 0;
    int ok, id = res_number(name, &ok);
    const unsigned char *p;
    HMENU menu;
    (void)inst;
    if (!ok)
        return NULL;
    p = res_find(WEEN_RT_MENU, id, &size);
    if (!p || size < 4)
        return NULL;
    menu = CreateMenu();
    if (!menu)
        return NULL;
    menu_level(menu, p + 4 + rd16(p + 2), p + size, 0);
    return menu;
}

/* An accelerator table: eight bytes an entry, the last one flagged. The rows
 * go to CreateAcceleratorTable, which is what an application would have
 * called with a table of its own. */
HACCEL LoadAcceleratorsA(HINSTANCE inst, LPCSTR name)
{
    unsigned size = 0;
    int ok, id = res_number(name, &ok);
    const unsigned char *p;
    ACCEL rows[256];
    int n = 0;
    (void)inst;
    if (!ok)
        return NULL;
    p = res_find(WEEN_RT_ACCELERATOR, id, &size);
    if (!p)
        return NULL;
    while ((unsigned)(n + 1) * 8 <= size && n < (int)(sizeof rows / sizeof rows[0])) {
        unsigned flags = rd16(p + n * 8);
        rows[n].fVirt = (BYTE)(flags & 0x7F);
        rows[n].key = (WORD)rd16(p + n * 8 + 2);
        rows[n].cmd = (WORD)rd16(p + n * 8 + 4);
        n++;
        if (flags & 0x80)
            break;
    }
    return n ? CreateAcceleratorTableA(rows, n) : NULL;
}

/* A dialog resource is the template itself, so both of these are a lookup
 * and the call the program could have made with a template of its own. */
INT_PTR DialogBoxParamA(HINSTANCE inst, LPCSTR name, HWND owner, DLGPROC proc,
                        LPARAM param)
{
    int ok, id = res_number(name, &ok);
    const unsigned char *p = ok ? res_find(WEEN_RT_DIALOG, id, NULL) : NULL;
    if (!p)
        return -1;
    return DialogBoxIndirectParamA(inst, (LPCDLGTEMPLATEA)p, owner, proc, param);
}

HWND CreateDialogParamA(HINSTANCE inst, LPCSTR name, HWND owner, DLGPROC proc,
                        LPARAM param)
{
    int ok, id = res_number(name, &ok);
    const unsigned char *p = ok ? res_find(WEEN_RT_DIALOG, id, NULL) : NULL;
    if (!p)
        return NULL;
    return CreateDialogIndirectParamA(inst, (LPCDLGTEMPLATEA)p, owner, proc,
                                      param);
}

/* The W forms take a name as FindResourceW does: a number, "#n" or a
 * string. */
static const unsigned char *dialog_template_w(LPCWSTR name)
{
    res_key n, t;
    HRSRC e;
    if (!name)
        return NULL;
    n = key_w(name);
    t = key_num(WEEN_RT_DIALOG);
    e = find_resource(&n, &t);
    return e ? res_data((const unsigned char *)e, NULL) : NULL;
}

INT_PTR DialogBoxParamW(HINSTANCE inst, LPCWSTR name, HWND owner, DLGPROC proc,
                        LPARAM param)
{
    const unsigned char *p = dialog_template_w(name);
    if (!p)
        return -1;
    return DialogBoxIndirectParamW(inst, (LPCDLGTEMPLATEA)p, owner, proc, param);
}

HWND CreateDialogParamW(HINSTANCE inst, LPCWSTR name, HWND owner, DLGPROC proc,
                        LPARAM param)
{
    const unsigned char *p = dialog_template_w(name);
    if (!p)
        return NULL;
    return CreateDialogIndirectParamW(inst, (LPCDLGTEMPLATEA)p, owner, proc,
                                      param);
}

/* A bitmap a program keeps in its script.
 *
 * One lookup and no directory: a BITMAP resource is a .bmp with its
 * fourteen-byte file header taken off, which is a plain DIB, and that is what
 * the image reader takes. A toolbar's strip of button pictures is the usual
 * reason to want one. The name is a number or a string, as FindResource
 * takes it: `LoadBitmapA(NULL, "FILEDLG")` finds the bitmap the script
 * names FILEDLG. */
HBITMAP LoadBitmapA(HINSTANCE inst, LPCSTR name)
{
    unsigned size = 0;
    const unsigned char *p;
    res_key n, t;
    HRSRC e;
    (void)inst;
    if (!name)
        return NULL;
    n = key_a(name);
    t = key_num(WEEN_RT_BITMAP);
    e = find_resource(&n, &t);
    if (!e)
        return NULL;
    p = res_data((const unsigned char *)e, &size);
    if (!size)
        return NULL;
    return ween_bitmap_from_dib(p, size);
}

/* An icon a program keeps in its script.
 *
 * What the name asks for is an RT_GROUP_ICON: a directory of the sizes the
 * icon was drawn at, each row naming an RT_ICON of its own. So this is two
 * lookups -- the directory, then the image -- and the image is a
 * BITMAPINFOHEADER with the colours and the mask stacked under it, which is
 * what the .ico reader already takes.
 *
 * The row picked is the one nearest the size a window wears in its caption,
 * and of those the one with the most colours: an icon file usually carries
 * the sixteen colour image ahead of the two hundred and fifty six colour
 * one, and taking the first gives a flat, wrong-coloured icon.
 *
 * A stock icon -- IDI_APPLICATION and its neighbours -- is not in any script
 * and there is no art for one here, so it answers with nothing, as it did
 * before: a window with no icon draws none rather than a wrong one. */
HICON LoadIconA(HINSTANCE inst, LPCSTR name)
{
    unsigned size = 0, count, best_id = 0;
    int ok, id = res_number(name, &ok);
    const unsigned char *dir, *img;
    int best_d = 1 << 20, best_bpp = -1;
    (void)inst;
    if (!ok || id <= 0)
        return NULL;
    dir = res_find(WEEN_RT_GROUP_ICON, id, &size);
    if (!dir || size < 6)
        return NULL;
    count = rd16(dir + 4);
    if (!count || 6 + count * 14 > size)
        return NULL;
    for (unsigned i = 0; i < count; i++) {
        const unsigned char *e = dir + 6 + i * 14;
        /* width, height, colours, reserved, planes, bitcount, bytes, id --
         * and a width of nought means 256, as it does in an .ico */
        int w = e[0] ? e[0] : 256;
        int bpp = (int)rd16(e + 6);
        int d = w > WEEN_NC_SMICON ? w - WEEN_NC_SMICON : WEEN_NC_SMICON - w;
        if (!bpp) { /* older scripts leave it out and count the colours */
            int colours = e[2];
            bpp = colours == 0 ? 8 : colours <= 2 ? 1 : colours <= 16 ? 4 : 8;
        }
        if (d < best_d || (d == best_d && bpp > best_bpp)) {
            best_d = d;
            best_bpp = bpp;
            best_id = rd16(e + 12);
        }
    }
    if (!best_id)
        return NULL;
    size = 0;
    img = res_find(WEEN_RT_ICON, (int)best_id, &size);
    if (!img || !size)
        return NULL;
    return ween_icon_from_bits(img, size);
}

/* A cursor a program keeps in its script.
 *
 * The same two steps as an icon: an RT_GROUP_CURSOR directory naming the
 * sizes it was drawn at, each row an RT_CURSOR of its own, whose data is the
 * hot spot -- two words -- and then the image laid out as an icon's is. The
 * row picked is the one nearest the size a cursor is shown at, and of those
 * the one with the most colours. A cursor is made once and the same handle
 * given every time after, as LoadCursor's shared cursors are. */
#define WEEN_RT_CURSOR 1
#define WEEN_RT_GROUP_CURSOR 12
#define WEEN_CURSOR_SIZE 32

HCURSOR ween_cursor_resource(LPCSTR name)
{
    static struct {
        const unsigned char *entry;
        HCURSOR cursor;
    } made[32];
    static int nmade;
    res_key t = key_num(WEEN_RT_GROUP_CURSOR), n;
    const unsigned char *entry, *dir, *img;
    unsigned size = 0, count, best_id = 0;
    int best_d = 1 << 20, best_bpp = -1;
    HCURSOR cursor;
    if (!name)
        return NULL;
    n = key_a(name);
    entry = res_entry(&t, &n);
    if (!entry)
        return NULL;
    for (int i = 0; i < nmade; i++)
        if (made[i].entry == entry)
            return made[i].cursor;
    dir = res_data(entry, &size);
    if (size < 6)
        return NULL;
    count = rd16(dir + 4);
    if (!count || 6 + count * 14 > size)
        return NULL;
    for (unsigned i = 0; i < count; i++) {
        /* width, height (doubled, for the mask under the colours), planes,
         * bits a pixel, bytes, id */
        const unsigned char *e = dir + 6 + i * 14;
        int w = (int)rd16(e);
        int bpp = (int)rd16(e + 6);
        int d = w > WEEN_CURSOR_SIZE ? w - WEEN_CURSOR_SIZE : WEEN_CURSOR_SIZE - w;
        if (d < best_d || (d == best_d && bpp > best_bpp)) {
            best_d = d;
            best_bpp = bpp;
            best_id = rd16(e + 12);
        }
    }
    if (!best_id)
        return NULL;
    size = 0;
    img = res_find(WEEN_RT_CURSOR, (int)best_id, &size);
    if (!img || size < 4)
        return NULL;
    cursor = ween_cursor_from_bits(img + 4, size - 4, (int)rd16(img),
                                   (int)rd16(img + 2));
    if (!cursor)
        return NULL;
    ((ween_cursor *)cursor)->shared = 1;
    if (nmade < (int)(sizeof made / sizeof made[0])) {
        made[nmade].entry = entry;
        made[nmade].cursor = cursor;
        nmade++;
    }
    return cursor;
}
