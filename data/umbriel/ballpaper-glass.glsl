// Optional compositor-owned effect: samples the live desktop, before client text.
// Tune these constants here; ext-background-effect does not expose strength.
const float ballpaper_blur = 4.0;
const float ballpaper_warp = 2.0;
vec4 backdrop(vec2 uv) {
    vec2 pixel = 1.0 / max(umbriel_size, vec2(1.0));
    vec2 p = uv + vec2(sin(uv.y * 24.0), sin(uv.x * 24.0)) * pixel * ballpaper_warp;
    vec4 color = vec4(0.0);
    float total = 0.0;
    for (int y = -3; y <= 3; ++y) {
        for (int x = -3; x <= 3; ++x) {
            vec2 tap = vec2(float(x), float(y));
            float weight = exp(-dot(tap, tap) / 4.0);
            color += umbriel_sample(p + tap * pixel * ballpaper_blur * 0.5) * weight;
            total += weight;
        }
    }
    return color / total;
}
