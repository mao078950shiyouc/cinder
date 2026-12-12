/* Self-drawn canvas: RGBA framebuffer, CoreGraphics rasterization,
 * CoreText glyphs and PPM export.  All of this is C; the system frameworks
 * are Apple's public C APIs (CoreGraphics/CoreText). */
#define _POSIX_C_SOURCE 200809L

#include "cinder.h"

#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct Canvas {
    int width;
    int height;
    unsigned char *pixels;
    CGContextRef context;
    CGColorSpaceRef space;
};

static CFStringRef cf_string_bytes(const char *bytes, size_t len) {
    return CFStringCreateWithBytes(kCFAllocatorDefault,
                                   (const UInt8 *)bytes, (CFIndex)len,
                                   kCFStringEncodingUTF8, false);
}

static CFStringRef cf_string_cstr(const char *text) {
    return CFStringCreateWithCString(kCFAllocatorDefault, text,
                                     kCFStringEncodingUTF8);
}

static bool starts_rtl(const char *text, size_t len) {
    size_t offset = 0;
    while (offset < len) {
        uint32_t codepoint;
        size_t used = utf8_decode(text + offset, len - offset, &codepoint);
        if (used == 0) {
            break;
        }
        if (codepoint == 0x200E) {
            return false;
        }
        if (codepoint == 0x200F) {
            return true;
        }
        if (codepoint < 0x80 &&
            ((codepoint >= 'a' && codepoint <= 'z') ||
             (codepoint >= 'A' && codepoint <= 'Z'))) {
            return false;
        }
        if ((codepoint >= 0x0590 && codepoint <= 0x08FF) ||
            (codepoint >= 0xFB1D && codepoint <= 0xFDFF) ||
            (codepoint >= 0xFE70 && codepoint <= 0xFEFF)) {
            return true;
        }
        if ((codepoint >= '0' && codepoint <= '9') ||
            (codepoint >= 0x00C0 && codepoint <= 0x024F) ||
            (codepoint >= 0x0370 && codepoint <= 0x03FF) ||
            (codepoint >= 0x0400 && codepoint <= 0x04FF) ||
            (codepoint >= 0x0531 && codepoint <= 0x058F)) {
            return false;
        }
        offset += used;
    }
    return false;
}

Canvas *canvas_new(int width, int height) {
    if (width <= 0 || height <= 0) {
        return NULL;
    }
    Canvas *canvas = xmalloc(sizeof *canvas);
    canvas->width = width;
    canvas->height = height;
    canvas->pixels = xmalloc((size_t)width * (size_t)height * 4);
    memset(canvas->pixels, 0, (size_t)width * (size_t)height * 4);
    canvas->space = CGColorSpaceCreateDeviceRGB();
    if (!canvas->space) {
        free(canvas->pixels);
        free(canvas);
        return NULL;
    }
    CGBitmapInfo info =
        (CGBitmapInfo)(kCGImageAlphaPremultipliedLast |
                       kCGBitmapByteOrder32Big);
    canvas->context = CGBitmapContextCreate(
        canvas->pixels, (size_t)width, (size_t)height, 8,
        (size_t)width * 4, canvas->space, info);
    if (!canvas->context) {
        if (canvas->context) {
            CGContextRelease(canvas->context);
        }
        if (canvas->space) {
            CGColorSpaceRelease(canvas->space);
        }
        free(canvas->pixels);
        free(canvas);
        return NULL;
    }
    return canvas;
}

void canvas_free(Canvas *canvas) {
    if (!canvas) {
        return;
    }
    CGContextRelease(canvas->context);
    CGColorSpaceRelease(canvas->space);
    free(canvas->pixels);
    free(canvas);
}

int canvas_width(const Canvas *canvas) {
    return canvas ? canvas->width : 0;
}

int canvas_height(const Canvas *canvas) {
    return canvas ? canvas->height : 0;
}

static double flip_y(const Canvas *canvas, double top, double height) {
    return (double)canvas->height - (top + height);
}

void canvas_fill(Canvas *canvas, double x, double y, double width,
                 double height, CanvasColor color) {
    CGContextSetRGBFillColor(canvas->context, color.r, color.g, color.b, 1.0);
    CGContextFillRect(canvas->context,
                      CGRectMake(x, flip_y(canvas, y, height), width, height));
}

void canvas_stroke(Canvas *canvas, double x, double y, double width,
                   double height, CanvasColor color) {
    CGContextSetRGBStrokeColor(canvas->context, color.r, color.g, color.b,
                               1.0);
    CGContextSetLineWidth(canvas->context, 1.0);
    CGContextStrokeRect(
        canvas->context,
        CGRectMake(x, flip_y(canvas, y, height), width, height));
}

void canvas_line(Canvas *canvas, double x1, double y1, double x2, double y2,
                 CanvasColor color) {
    CGContextSetRGBStrokeColor(canvas->context, color.r, color.g, color.b,
                               1.0);
    CGContextSetLineWidth(canvas->context, 1.0);
    CGContextMoveToPoint(canvas->context, x1,
                         (double)canvas->height - y1);
    CGContextAddLineToPoint(canvas->context, x2,
                            (double)canvas->height - y2);
    CGContextStrokePath(canvas->context);
}

void canvas_rounded(Canvas *canvas, double x, double y, double width,
                    double height, double radius, bool has_fill,
                    CanvasColor fill, bool has_stroke, CanvasColor stroke) {
    CGPathRef path = CGPathCreateWithRoundedRect(
        CGRectMake(x, flip_y(canvas, y, height), width, height), radius,
        radius, NULL);
    if (has_fill) {
        CGContextSetRGBFillColor(canvas->context, fill.r, fill.g, fill.b,
                                 1.0);
        CGContextAddPath(canvas->context, path);
        CGContextFillPath(canvas->context);
    }
    if (has_stroke) {
        CGContextSetRGBStrokeColor(canvas->context, stroke.r, stroke.g,
                                   stroke.b, 1.0);
        CGContextSetLineWidth(canvas->context, 1.0);
        CGContextAddPath(canvas->context, path);
        CGContextStrokePath(canvas->context);
    }
    CGPathRelease(path);
}

static CTLineRef make_line(const char *text, size_t len, double size,
                           CanvasColor color, bool bold, CTFontRef *out_font) {
    CFStringRef family =
        cf_string_cstr(bold ? "Menlo-Bold" : "Menlo");
    if (!family) {
        return NULL;
    }
    CTFontRef font = CTFontCreateWithName(family, size, NULL);
    CFRelease(family);
    if (!font) {
        return NULL;
    }
    CGColorRef foreground =
        CGColorCreateGenericRGB(color.r, color.g, color.b, 1.0);
    if (!foreground) {
        CFRelease(font);
        return NULL;
    }
    CFStringRef keys[2] = {kCTFontAttributeName,
                           kCTForegroundColorAttributeName};
    CFTypeRef values[2] = {(CFTypeRef)font, (CFTypeRef)foreground};
    CFDictionaryRef attributes = CFDictionaryCreate(
        kCFAllocatorDefault, (const void **)keys, (const void **)values, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef string = cf_string_bytes(text, len);
    if (!attributes || !string) {
        if (attributes) {
            CFRelease(attributes);
        }
        if (string) {
            CFRelease(string);
        }
        CFRelease(foreground);
        CFRelease(font);
        return NULL;
    }
    CFAttributedStringRef attributed =
        CFAttributedStringCreate(kCFAllocatorDefault, string, attributes);
    CFRelease(string);
    CFRelease(attributes);
    CFRelease(foreground);
    if (!attributed) {
        CFRelease(font);
        return NULL;
    }
    CTLineRef line = CTLineCreateWithAttributedString(attributed);
    CFRelease(attributed);
    if (!line) {
        CFRelease(font);
        return NULL;
    }
    *out_font = font;
    return line;
}

static void draw_text_common(Canvas *canvas, double x, double y, double size,
                             CanvasColor color, const char *text, size_t len,
                             bool bold) {
    if (len == 0) {
        return;
    }
    Buf prefixed;
    buf_init(&prefixed);
    if (starts_rtl(text, len)) {
        buf_append(&prefixed, "\xE2\x80\x8F", 3); /* RLM */
    }
    buf_append(&prefixed, text, len);
    CTFontRef font = NULL;
    CTLineRef line =
        make_line(prefixed.data, prefixed.len, size, color, bold, &font);
    buf_free(&prefixed);
    if (!line) {
        return;
    }
    double ascent = CTFontGetAscent(font);
    CGContextSetTextPosition(canvas->context, x,
                             (double)canvas->height - (y + ascent));
    CTLineDraw(line, canvas->context);
    CFRelease(line);
    CFRelease(font);
}

void canvas_text(Canvas *canvas, double x, double y, double size,
                 CanvasColor color, const char *text, size_t len) {
    draw_text_common(canvas, x, y, size, color, text, len, false);
}

void canvas_text_bold(Canvas *canvas, double x, double y, double size,
                      CanvasColor color, const char *text, size_t len) {
    draw_text_common(canvas, x, y, size, color, text, len, true);
}

double canvas_text_width(Canvas *canvas, double size, const char *text,
                         size_t len) {
    (void)canvas;
    if (len == 0) {
        return 0.0;
    }
    CFStringRef family = cf_string_cstr("Menlo");
    if (!family) {
        return 0.0;
    }
    CTFontRef font = CTFontCreateWithName(family, size, NULL);
    CFRelease(family);
    if (!font) {
        return 0.0;
    }
    CGColorRef foreground = CGColorCreateGenericRGB(1.0, 1.0, 1.0, 1.0);
    if (!foreground) {
        CFRelease(font);
        return 0.0;
    }
    CFStringRef keys[2] = {kCTFontAttributeName,
                           kCTForegroundColorAttributeName};
    CFTypeRef values[2] = {(CFTypeRef)font, (CFTypeRef)foreground};
    CFDictionaryRef attributes = CFDictionaryCreate(
        kCFAllocatorDefault, (const void **)keys, (const void **)values, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef string = cf_string_bytes(text, len);
    double width = 0.0;
    if (attributes && string) {
        CFAttributedStringRef attributed = CFAttributedStringCreate(
            kCFAllocatorDefault, string, attributes);
        if (attributed) {
            CTLineRef line = CTLineCreateWithAttributedString(attributed);
            if (line) {
                width = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
                CFRelease(line);
            }
            CFRelease(attributed);
        }
    }
    if (string) {
        CFRelease(string);
    }
    if (attributes) {
        CFRelease(attributes);
    }
    CFRelease(foreground);
    CFRelease(font);
    return width;
}

void canvas_text_fit(Canvas *canvas, double x, double y, double size,
                     CanvasColor color, const char *text, size_t len,
                     double max_width) {
    if (max_width <= 0.0 || len == 0) {
        return;
    }
    if (canvas_text_width(canvas, size, text, len) > max_width) {
        size_t cut = len;
        while (cut > 0) {
            cut--;
            while (cut > 0 && ((unsigned char)text[cut] & 0xC0) == 0x80) {
                cut--;
            }
            if (canvas_text_width(canvas, size, text, cut) <= max_width) {
                len = cut;
                break;
            }
        }
    }
    canvas_text(canvas, x, y, size, color, text, len);
}

void *canvas_cgimage(Canvas *canvas) {
    CGDataProviderRef provider = CGDataProviderCreateWithData(
        NULL, canvas->pixels,
        (size_t)canvas->width * (size_t)canvas->height * 4, NULL);
    if (!provider) {
        return NULL;
    }
    CGBitmapInfo info =
        (CGBitmapInfo)(kCGImageAlphaPremultipliedLast |
                       kCGBitmapByteOrder32Big);
    CGImageRef image = CGImageCreate(
        (size_t)canvas->width, (size_t)canvas->height, 8, 32,
        (size_t)canvas->width * 4, canvas->space, info, provider, NULL, 0,
        kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    return image;
}

char *canvas_write_ppm(Canvas *canvas, const char *path, int out_width,
                       int out_height) {
    if (out_width <= 0) {
        out_width = canvas->width;
    }
    if (out_height <= 0) {
        out_height = canvas->height;
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        Buf error;
        buf_init(&error);
        char message[512];
        snprintf(message, sizeof message, "cannot write '%s': %s", path,
                 strerror(errno));
        buf_append_cstr(&error, message);
        return buf_take(&error);
    }
    fprintf(file, "P6\n%d %d\n255\n", out_width, out_height);
    unsigned char *row = xmalloc((size_t)out_width * 3);
    for (int y = 0; y < out_height; y++) {
        int source_y = (int)((long long)y * canvas->height / out_height);
        for (int x = 0; x < out_width; x++) {
            int source_x = (int)((long long)x * canvas->width / out_width);
            unsigned char *pixel =
                canvas->pixels +
                ((size_t)source_y * canvas->width + source_x) * 4;
            row[x * 3 + 0] = pixel[0];
            row[x * 3 + 1] = pixel[1];
            row[x * 3 + 2] = pixel[2];
        }
        if (fwrite(row, 1, (size_t)out_width * 3, file) !=
            (size_t)out_width * 3) {
            free(row);
            fclose(file);
            Buf error;
            buf_init(&error);
            char message[512];
            snprintf(message, sizeof message, "cannot write '%s': %s", path,
                     strerror(errno));
            buf_append_cstr(&error, message);
            return buf_take(&error);
        }
    }
    free(row);
    if (fclose(file) != 0) {
        Buf error;
        buf_init(&error);
        char message[512];
        snprintf(message, sizeof message, "cannot write '%s': %s", path,
                 strerror(errno));
        buf_append_cstr(&error, message);
        return buf_take(&error);
    }
    return NULL;
}
