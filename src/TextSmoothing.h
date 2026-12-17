#pragma once

#include <SDL3/SDL.h>
#include <algorithm>
#include <limits>
#include <vector>

// Average every supersampled pixel, weighting color by alpha so transparent
// borders do not darken the antialiased edges. The input uses RGBA byte order.
inline SDL_Surface* DownsampleTextSurface(SDL_Surface* source, int factor) {
    if (!source || source->format != SDL_PIXELFORMAT_RGBA32 || factor < 1) return nullptr;
    SDL_Surface* result = SDL_CreateSurface((source->w - 1) / factor + 1,
        (source->h - 1) / factor + 1, SDL_PIXELFORMAT_RGBA32);
    if (!result) return nullptr;
    if (!SDL_LockSurface(source)) {
        SDL_DestroySurface(result);
        return nullptr;
    }
    if (!SDL_LockSurface(result)) {
        SDL_UnlockSurface(source);
        SDL_DestroySurface(result);
        return nullptr;
    }
    for (int y = 0; y < result->h; ++y) for (int x = 0; x < result->w; ++x) {
        Uint64 red = 0, green = 0, blue = 0, alpha = 0;
        const int right = std::min(source->w, (x + 1) * factor);
        const int bottom = std::min(source->h, (y + 1) * factor);
        for (int sy = y * factor; sy < bottom; ++sy) {
            const auto* row = static_cast<const Uint8*>(source->pixels) + sy * source->pitch;
            for (int sx = x * factor; sx < right; ++sx) {
                const auto* pixel = row + sx * 4;
                red += (Uint64)pixel[0] * pixel[3];
                green += (Uint64)pixel[1] * pixel[3];
                blue += (Uint64)pixel[2] * pixel[3];
                alpha += pixel[3];
            }
        }
        const Uint64 count = (Uint64)(right - x * factor) * (bottom - y * factor);
        auto* pixel = static_cast<Uint8*>(result->pixels) + y * result->pitch + x * 4;
        pixel[0] = alpha ? (Uint8)((red + alpha / 2) / alpha) : 0;
        pixel[1] = alpha ? (Uint8)((green + alpha / 2) / alpha) : 0;
        pixel[2] = alpha ? (Uint8)((blue + alpha / 2) / alpha) : 0;
        pixel[3] = (Uint8)((alpha + count / 2) / count);
    }
    SDL_UnlockSurface(result);
    SDL_UnlockSurface(source);
    return result;
}

// Bake a soft, slightly downward black shadow behind cached, already-filtered
// text. Two separable box passes form a smooth tent kernel in linear time;
// foreground pixels remain sharp and no additional per-frame draw is needed.
inline SDL_Surface* AddTextBlurShadow(SDL_Surface* source, int boxRadius, Uint8 opacity, int& padding) {
    padding = 0;
    if (!source || source->format != SDL_PIXELFORMAT_RGBA32 || source->w <= 0 ||
        source->h <= 0 || boxRadius < 1 || opacity == 0) return nullptr;
    boxRadius = std::min(boxRadius, 24);
    const int offsetY = std::max(1, boxRadius / 2);
    const int pad = boxRadius * 2 + offsetY;
    if (source->w > std::numeric_limits<int>::max() - 2*pad ||
        source->h > std::numeric_limits<int>::max() - 2*pad) return nullptr;
    const int w = source->w + 2*pad, h = source->h + 2*pad;
    if (size_t(w) > std::numeric_limits<size_t>::max() / size_t(h)) return nullptr;
    const size_t count = size_t(w) * size_t(h);
    std::vector<Uint8> mask, scratch;
    try {
        mask.resize(count, 0);
        scratch.resize(count, 0);
    } catch (...) { return nullptr; }
    SDL_Surface* result = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    if (!result) return nullptr;
    if (!SDL_LockSurface(source)) { SDL_DestroySurface(result); return nullptr; }
    if (!SDL_LockSurface(result)) {
        SDL_UnlockSurface(source);
        SDL_DestroySurface(result);
        return nullptr;
    }
    for (int y = 0; y < source->h; ++y) {
        const auto* row = static_cast<const Uint8*>(source->pixels) + size_t(y) * source->pitch;
        auto* alpha = mask.data() + size_t(y + pad + offsetY) * w + pad;
        for (int x = 0; x < source->w; ++x) alpha[x] = row[size_t(x) * 4 + 3];
    }

    auto boxPass = [&](const std::vector<Uint8>& input, std::vector<Uint8>& output, bool horizontal) {
        const int lines = horizontal ? h : w, length = horizontal ? w : h;
        const size_t step = horizontal ? 1 : size_t(w);
        const int divisor = boxRadius * 2 + 1;
        for (int line = 0; line < lines; ++line) {
            const size_t base = horizontal ? size_t(line) * w : size_t(line);
            int sum = 0;
            for (int i = 0; i <= boxRadius && i < length; ++i) sum += input[base + size_t(i) * step];
            for (int i = 0; i < length; ++i) {
                output[base + size_t(i) * step] = (Uint8)((sum + divisor / 2) / divisor);
                if (i >= boxRadius) sum -= input[base + size_t(i - boxRadius) * step];
                if (i < length - boxRadius - 1) sum += input[base + size_t(i + boxRadius + 1) * step];
            }
        }
    };
    for (int pass = 0; pass < 2; ++pass) {
        boxPass(mask, scratch, true);
        boxPass(scratch, mask, false);
    }

    for (int y = 0; y < h; ++y) {
        auto* out = static_cast<Uint8*>(result->pixels) + size_t(y) * result->pitch;
        const auto* foreground = y >= pad && y < pad + source->h
            ? static_cast<const Uint8*>(source->pixels) + size_t(y - pad) * source->pitch : nullptr;
        for (int x = 0; x < w; ++x, out += 4) {
            const unsigned shadow = (unsigned(mask[size_t(y) * w + x]) * opacity + 127) / 255;
            if (foreground && x >= pad && x < pad + source->w) {
                const auto* pixel = foreground + size_t(x - pad) * 4;
                const unsigned fa = pixel[3];
                const unsigned oa = fa + (shadow * (255 - fa) + 127) / 255;
                // Straight-alpha source-over: do not darken antialiased glyph
                // colors a second time when the GPU blends this cached texture.
                for (int c = 0; c < 3; ++c) out[c] = oa ? (Uint8)((pixel[c] * fa + oa / 2) / oa) : 0;
                out[3] = (Uint8)oa;
            } else {
                out[0] = out[1] = out[2] = 0;
                out[3] = (Uint8)shadow;
            }
        }
    }
    SDL_UnlockSurface(result);
    SDL_UnlockSurface(source);
    padding = pad;
    return result;
}
