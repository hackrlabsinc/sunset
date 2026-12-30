// Finds fonts with Fontconfig, shapes text with HarfBuzz and reads outlines with FreeType.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// `style` of `sunset_text_*` is the weight from 1 to 1000, with this bit for italics.
enum { STYLE_ITALIC = 1 << 16, WEIGHT_MASK = 0xFFFF };

typedef struct {
    const uint8_t *text;
    size_t length;
    const char *family;
    uint32_t style;
    float size;
    float tracking;
    // OpenType features such as "liga=0,smcp", separated by commas and ending with a zero byte.
    const char *features;
} Line;

#if defined(__linux__) && __has_include(<fontconfig/fontconfig.h>)

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include <hb-ft.h>
#include <hb.h>
#include <pthread.h>
#include <stdlib.h>
#include <strings.h>

__asm__(".section .deplibs,\"MS\",@llvm_dependent_libraries,1\n"
        ".asciz \"freetype\"\n.asciz \"harfbuzz\"\n.asciz \"fontconfig\"\n.previous\n");

enum { MAX_FACES = 24, MAX_RUNS = 256, MAX_AXES = 16, MAX_FEATURES = 32, FAMILY_SIZE = 140 };

typedef struct {
    // What `find_face` was asked for.
    char family[FAMILY_SIZE];
    uint32_t style, needed;
    FT_Face face;
    hb_font_t *shaper;
    // The size that both have now, in 1/64 pixel.
    FT_F26Dot6 size;
    uint64_t used;
} LoadedFace;

typedef struct {
    size_t start, end;
    LoadedFace *font;
    bool is_rtl;
} Run;

typedef void (*GlyphVisitor)(LoadedFace *font, uint32_t glyph, uint32_t cluster, float x, float y, float advance, void *context);

// FreeType allows one user of a library at a time.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static FT_Library library;
static LoadedFace faces[MAX_FACES];
static uint64_t turn;

// Reads variations such as "wght=700,slnt=-10" and applies them to a variable font.
static void apply_variations(FT_Face face, const char *variations) {
    FT_MM_Var *axes = NULL;
    if (!variations || FT_Get_MM_Var(face, &axes) != 0) return;
    FT_Fixed values[MAX_AXES];
    FT_UInt count = axes->num_axis < MAX_AXES ? axes->num_axis : MAX_AXES;
    for (FT_UInt i = 0; i < count; i++) {
        values[i] = axes->axis[i].def;
        char tag[6] = {(char)(axes->axis[i].tag >> 24), (char)(axes->axis[i].tag >> 16), (char)(axes->axis[i].tag >> 8),
                       (char)axes->axis[i].tag, '=', 0};
        const char *found = strstr(variations, tag);
        if (found) values[i] = (FT_Fixed)(strtod(found + 5, NULL) * 65536.0);
    }
    FT_Set_Var_Design_Coordinates(face, count, values);
    FT_Done_MM_Var(library, axes);
}

static bool load_match(FcPattern *match, LoadedFace *slot) {
    FcChar8 *file = NULL, *variations = NULL;
    int index = 0;
    if (FcPatternGetString(match, FC_FILE, 0, &file) != FcResultMatch) return false;
    FcPatternGetInteger(match, FC_INDEX, 0, &index);
    if (index < 0 || FT_New_Face(library, (const char *)file, index, &slot->face) != 0) return false;
    if (FcPatternGetString(match, FC_FONT_VARIATIONS, 0, &variations) == FcResultMatch) apply_variations(slot->face, (const char *)variations);
    slot->shaper = hb_ft_font_create_referenced(slot->face);
    hb_ft_font_set_load_flags(slot->shaper, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
    return true;
}

static LoadedFace *oldest_slot(void) {
    LoadedFace *oldest = &faces[0];
    for (int i = 0; i < MAX_FACES; i++) {
        if (!faces[i].face) return &faces[i];
        if (faces[i].used < oldest->used) oldest = &faces[i];
    }
    hb_font_destroy(oldest->shaper);
    FT_Done_Face(oldest->face);
    memset(oldest, 0, sizeof *oldest);
    return oldest;
}

// The font for `line`, or the closest one that has `needed` if that isn't 0.
static LoadedFace *find_face(const Line *line, uint32_t needed) {
    for (int i = 0; i < MAX_FACES; i++) {
        if (faces[i].face && faces[i].style == line->style && faces[i].needed == needed && strncmp(faces[i].family, line->family, FAMILY_SIZE - 1) == 0) {
            faces[i].used = ++turn;
            return &faces[i];
        }
    }
    FcPattern *wanted = FcPatternBuild(
        NULL, FC_FAMILY, FcTypeString, line->family, FC_WEIGHT, FcTypeDouble, FcWeightFromOpenTypeDouble(line->style & WEIGHT_MASK),
        FC_SLANT, FcTypeInteger, line->style & STYLE_ITALIC ? FC_SLANT_ITALIC : FC_SLANT_ROMAN, FC_SCALABLE, FcTypeBool, FcTrue,
        FC_COLOR, FcTypeBool, FcFalse, (char *)NULL);
    if (!wanted) return NULL;
    if (needed) {
        FcCharSet *characters = FcCharSetCreate();
        FcCharSetAddChar(characters, needed);
        FcPatternAddCharSet(wanted, FC_CHARSET, characters);
        FcCharSetDestroy(characters);
    }
    FcConfigSubstitute(NULL, wanted, FcMatchPattern);
    FcDefaultSubstitute(wanted);
    FcResult result;
    FcPattern *match = FcFontMatch(NULL, wanted, &result);
    LoadedFace *slot = NULL;
    if (match) {
        slot = oldest_slot();
        if (load_match(match, slot)) {
            strncpy(slot->family, line->family, FAMILY_SIZE - 1);
            slot->style = line->style;
            slot->needed = needed;
            slot->used = ++turn;
        } else slot = NULL;
        FcPatternDestroy(match);
    }
    FcPatternDestroy(wanted);
    return slot;
}

static uint32_t next_character(const uint8_t *text, size_t length, size_t *at) {
    FcChar32 character = 0;
    int size = FcUtf8ToUcs4(text + *at, &character, (int)(length - *at));
    *at += size > 0 ? (size_t)size : 1;
    return size > 0 ? character : 0xFFFD;
}

// 1 for left to right, -1 for right to left, and 0 for spaces, digits and signs, which follow what is before them.
static int direction_of(uint32_t character) {
    hb_unicode_funcs_t *unicode = hb_unicode_funcs_get_default();
    hb_script_t script = hb_unicode_script(unicode, character);
    if (script == HB_SCRIPT_COMMON || script == HB_SCRIPT_INHERITED || script == HB_SCRIPT_UNKNOWN) return 0;
    return hb_script_get_horizontal_direction(script) == HB_DIRECTION_RTL ? -1 : 1;
}

// Splits the line where the font or direction changes. The runs are in the order they are drawn.
static int split_runs(const Line *line, Run *runs) {
    LoadedFace *main_face = find_face(line, 0);
    if (!main_face) return 0;
    int count = 0;
    int base = 0;
    int direction = 1;
    for (size_t at = 0; at < line->length;) {
        size_t start = at;
        uint32_t character = next_character(line->text, line->length, &at);
        int own = direction_of(character);
        if (own != 0) direction = own;
        if (base == 0) base = own;
        LoadedFace *font = main_face;
        if (own == 0 && count > 0 && FT_Get_Char_Index(runs[count - 1].font->face, character)) font = runs[count - 1].font;
        else if (!FT_Get_Char_Index(main_face->face, character)) {
            LoadedFace *other = find_face(line, character);
            if (other && FT_Get_Char_Index(other->face, character)) font = other;
        }
        bool is_rtl = direction < 0;
        if (count > 0 && runs[count - 1].font == font && runs[count - 1].is_rtl == is_rtl) {
            runs[count - 1].end = at;
            continue;
        }
        if (count == MAX_RUNS) break;
        runs[count++] = (Run){start, at, font, is_rtl};
    }
    if (base < 0) {
        for (int i = 0; i < count / 2; i++) {
            Run swapped = runs[i];
            runs[i] = runs[count - 1 - i];
            runs[count - 1 - i] = swapped;
        }
    }
    return count;
}

static unsigned read_features(const char *text, hb_feature_t *features) {
    unsigned count = 0;
    while (*text && count < MAX_FEATURES) {
        const char *end = strchr(text, ',');
        int length = end ? (int)(end - text) : (int)strlen(text);
        if (hb_feature_from_string(text, length, &features[count])) count++;
        text += length + (end ? 1 : 0);
    }
    return count;
}

static void set_size(LoadedFace *font, float size) {
    FT_F26Dot6 wanted = (FT_F26Dot6)(size * 64.0f + 0.5f);
    if (font->size == wanted) return;
    FT_Set_Char_Size(font->face, 0, wanted, 72, 72);
    hb_ft_font_changed(font->shaper);
    font->size = wanted;
}

// Calls `visit` for each glyph, and returns how far the line goes.
static float visit_line(const Line *line, GlyphVisitor visit, void *context) {
    static Run runs[MAX_RUNS];
    int count = split_runs(line, runs);
    float x = 0;
    hb_feature_t features[MAX_FEATURES];
    unsigned feature_count = read_features(line->features, features);
    static hb_buffer_t *buffer;
    if (!buffer) buffer = hb_buffer_create();
    for (int i = 0; i < count; i++) {
        LoadedFace *font = runs[i].font;
        set_size(font, line->size);
        hb_buffer_clear_contents(buffer);
        hb_buffer_add_utf8(buffer, (const char *)line->text, (int)line->length, (unsigned)runs[i].start, (int)(runs[i].end - runs[i].start));
        hb_buffer_guess_segment_properties(buffer);
        hb_buffer_set_direction(buffer, runs[i].is_rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_shape(font->shaper, buffer, features, feature_count);
        unsigned glyphs = 0;
        const hb_glyph_info_t *infos = hb_buffer_get_glyph_infos(buffer, &glyphs);
        const hb_glyph_position_t *positions = hb_buffer_get_glyph_positions(buffer, &glyphs);
        for (unsigned g = 0; g < glyphs; g++) {
            float advance = (float)positions[g].x_advance / 64.0f;
            if (positions[g].x_advance != 0) advance += line->tracking;
            if (visit) visit(font, infos[g].codepoint, infos[g].cluster, x + (float)positions[g].x_offset / 64.0f, (float)positions[g].y_offset / 64.0f, advance, context);
            x += advance;
        }
    }
    return x;
}

// Outlines as numbers: each command, then its places. The caller asks again with more room if they don't fit.
typedef enum { OUTLINE_GLYPH = 0, OUTLINE_MOVE = 1, OUTLINE_LINE = 2, OUTLINE_CURVE = 3 } OutlineCommand;

typedef struct {
    float *numbers;
    size_t capacity, count;
    float x, y;
    FT_Vector last;
} Outline;

static void add_number(Outline *out, float number) {
    if (out->count < out->capacity) out->numbers[out->count] = number;
    out->count++;
}

// Font units are 1/64 pixel, and go up.
static void add_place(Outline *out, float x, float y) {
    add_number(out, out->x + x / 64.0f);
    add_number(out, out->y - y / 64.0f);
}

static int outline_move(const FT_Vector *to, void *context) {
    Outline *out = context;
    add_number(out, OUTLINE_MOVE);
    add_place(out, (float)to->x, (float)to->y);
    out->last = *to;
    return 0;
}

static int outline_line(const FT_Vector *to, void *context) {
    Outline *out = context;
    add_number(out, OUTLINE_LINE);
    add_place(out, (float)to->x, (float)to->y);
    out->last = *to;
    return 0;
}

static int outline_cubic(const FT_Vector *b, const FT_Vector *c, const FT_Vector *to, void *context) {
    Outline *out = context;
    add_number(out, OUTLINE_CURVE);
    add_place(out, (float)b->x, (float)b->y);
    add_place(out, (float)c->x, (float)c->y);
    add_place(out, (float)to->x, (float)to->y);
    out->last = *to;
    return 0;
}

static int outline_conic(const FT_Vector *control, const FT_Vector *to, void *context) {
    Outline *out = context;
    float x = (float)control->x * 2.0f, y = (float)control->y * 2.0f;
    add_number(out, OUTLINE_CURVE);
    add_place(out, ((float)out->last.x + x) / 3.0f, ((float)out->last.y + y) / 3.0f);
    add_place(out, ((float)to->x + x) / 3.0f, ((float)to->y + y) / 3.0f);
    add_place(out, (float)to->x, (float)to->y);
    out->last = *to;
    return 0;
}

static void outline_glyph(LoadedFace *font, uint32_t glyph, uint32_t cluster, float x, float y, float advance, void *context) {
    Outline *out = context;
    add_number(out, OUTLINE_GLYPH);
    add_number(out, (float)cluster);
    add_number(out, x);
    add_number(out, advance);
    if (FT_Load_Glyph(font->face, glyph, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0 || font->face->glyph->format != FT_GLYPH_FORMAT_OUTLINE) return;
    out->x = x;
    out->y = -y;
    static const FT_Outline_Funcs visitors = {outline_move, outline_line, outline_conic, outline_cubic, 0, 0};
    FT_Outline_Decompose(&font->face->glyph->outline, &visitors, out);
}

static bool start(void) { return library || (FT_Init_FreeType(&library) == 0 && FcInit()); }

static float measure_line(const Line *line, float *ascent, float *descent) {
    float advance = 0;
    pthread_mutex_lock(&lock);
    if (start()) {
        LoadedFace *face = find_face(line, 0);
        if (face) {
            float unit = line->size / (float)face->face->units_per_EM;
            *ascent = (float)face->face->ascender * unit;
            *descent = -(float)face->face->descender * unit;
        }
        advance = visit_line(line, NULL, NULL);
    }
    pthread_mutex_unlock(&lock);
    return advance;
}

static void outline_line_of_text(const Line *line, Outline *out) {
    pthread_mutex_lock(&lock);
    if (start()) visit_line(line, outline_glyph, out);
    pthread_mutex_unlock(&lock);
}

static int compare_names(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

// Writes the names of all families with outlines, sorted, each followed by a newline.
static size_t list_families(uint8_t *out, size_t capacity) {
    if (!FcInit()) return 0;
    FcPattern *any = FcPatternBuild(NULL, FC_SCALABLE, FcTypeBool, FcTrue, FC_COLOR, FcTypeBool, FcFalse, (char *)NULL);
    FcObjectSet *fields = FcObjectSetBuild(FC_FAMILY, (char *)NULL);
    FcFontSet *fonts = FcFontList(NULL, any, fields);
    size_t length = 0;
    if (fonts) {
        char **names = calloc((size_t)fonts->nfont + 1, sizeof *names);
        size_t count = 0;
        for (int i = 0; names && i < fonts->nfont; i++) {
            FcChar8 *name = NULL;
            if (FcPatternGetString(fonts->fonts[i], FC_FAMILY, 0, &name) == FcResultMatch && name[0] != '.') names[count++] = (char *)name;
        }
        if (names) qsort(names, count, sizeof *names, compare_names);
        for (size_t i = 0; i < count; i++) {
            size_t size = strlen(names[i]);
            if ((i > 0 && strcmp(names[i], names[i - 1]) == 0) || length + size + 1 > capacity) continue;
            memcpy(out + length, names[i], size);
            length += size;
            out[length++] = '\n';
        }
        free(names);
        FcFontSetDestroy(fonts);
    }
    FcObjectSetDestroy(fields);
    FcPatternDestroy(any);
    return length;
}

static int compare_styles(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

// Adds a style unless it is there already.
static size_t add_style(uint32_t *out, size_t capacity, size_t count, uint32_t style) {
    for (size_t i = 0; i < count; i++) if (out[i] == style) return count;
    if (count == capacity) return count;
    out[count] = style;
    return count + 1;
}

// Writes the styles that a family has, sorted. Variable fonts list the weights in steps of 100.
static size_t list_styles(const char *family, uint32_t *out, size_t capacity) {
    if (!FcInit()) return 0;
    FcPattern *wanted = FcPatternBuild(NULL, FC_FAMILY, FcTypeString, family, FC_SCALABLE, FcTypeBool, FcTrue, (char *)NULL);
    FcObjectSet *fields = FcObjectSetBuild(FC_WEIGHT, FC_SLANT, (char *)NULL);
    FcFontSet *fonts = FcFontList(NULL, wanted, fields);
    size_t count = 0;
    for (int i = 0; fonts && i < fonts->nfont; i++) {
        int slant = FC_SLANT_ROMAN;
        FcPatternGetInteger(fonts->fonts[i], FC_SLANT, 0, &slant);
        uint32_t italic = slant == FC_SLANT_ROMAN ? 0 : STYLE_ITALIC;
        double weight = FC_WEIGHT_REGULAR;
        FcRange *range = NULL;
        if (FcPatternGetRange(fonts->fonts[i], FC_WEIGHT, 0, &range) == FcResultMatch) {
            double low = 0, high = 0;
            FcRangeGetDouble(range, &low, &high);
            low = FcWeightToOpenTypeDouble(low);
            high = FcWeightToOpenTypeDouble(high);
            for (uint32_t step = 100; step <= 900; step += 100)
                if (step >= low && step <= high) count = add_style(out, capacity, count, step | italic);
        } else if (FcPatternGetDouble(fonts->fonts[i], FC_WEIGHT, 0, &weight) == FcResultMatch)
            count = add_style(out, capacity, count, (uint32_t)(FcWeightToOpenTypeDouble(weight) + 0.5) | italic);
    }
    if (fonts) FcFontSetDestroy(fonts);
    FcObjectSetDestroy(fields);
    FcPatternDestroy(wanted);
    qsort(out, count, sizeof *out, compare_styles);
    return count;
}

#else
#error "Text needs Fontconfig, FreeType and HarfBuzz, which this system doesn't have yet."
#endif

// `family` and `features` end with a zero byte. Returns how far the line goes.
float sunset_text_measure(
    const uint8_t *text, size_t length, const uint8_t *family, size_t family_length, uint32_t style, float size, float tracking,
    const uint8_t *features, size_t features_length, float *ascent, float *descent) {
    (void)family_length;
    (void)features_length;
    Line line = {text, length, (const char *)family, style, size, tracking, (const char *)features};
    return measure_line(&line, ascent, descent);
}

// Writes the outlines of the line, with its baseline at 0, and returns how many numbers they take.
uint64_t sunset_text_outline(
    const uint8_t *text, size_t length, const uint8_t *family, size_t family_length, uint32_t style, float size, float tracking,
    const uint8_t *features, size_t features_length, float *numbers, size_t capacity) {
    (void)family_length;
    (void)features_length;
    Line line = {text, length, (const char *)family, style, size, tracking, (const char *)features};
    Outline out = {.numbers = numbers, .capacity = capacity};
    outline_line_of_text(&line, &out);
    return out.count;
}

uint64_t sunset_text_families(uint8_t *out, size_t capacity) { return list_families(out, capacity); }

uint64_t sunset_text_styles(const uint8_t *family, size_t family_length, uint32_t *out, size_t capacity) {
    (void)family_length;
    return list_styles((const char *)family, out, capacity);
}
