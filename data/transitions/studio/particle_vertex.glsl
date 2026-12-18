precision highp float;
attribute vec4 homes;
attribute vec4 flock_seed;
uniform vec2 surface_size, size, pixel_scale;
uniform mat3 transform;
uniform float progress;
uniform vec3 from_colours[4], to_colours[4];
uniform vec2 from_centres[4], to_centres[4];
varying vec2 particle_from, particle_to;
varying vec3 particle_colour;
varying float particle_cloud, particle_alpha, particle_diameter;
const float PI = 3.141592653589793;
vec2 turn(vec2 p, float a) { return vec2(cos(a)*p.x-sin(a)*p.y, sin(a)*p.x+cos(a)*p.y); }
void main() {
    float group_index = mod(flock_seed.x, 4.0);
    int group = int(group_index);
    float generation = floor(flock_seed.x / 4.0);
    float born = generation < 0.5 ? 1.0 : smoothstep(0.16 + (generation - 1.0) * 0.035,
                                                                   0.24 + (generation - 1.0) * 0.035, progress);
    vec2 seed = flock_seed.yz;
    // Every particle has an actual source and destination. Motion and colour
    // reach those positions before opacity disappears; neither end is cut off.
    float delay = flock_seed.w * 0.025 + group_index * 0.008;
    float phase = clamp((progress - delay) / (1.0 - delay), 0.0, 1.0);
    float travel = phase * phase * (3.0 - 2.0 * phase);
    float gather = smoothstep(0.06, 0.34, phase) * (1.0 - smoothstep(0.68, 1.0, phase));
    float storm = smoothstep(0.22, 0.46, phase) * (1.0 - smoothstep(0.68, 0.94, phase));
    vec2 aspect = size / min(size.x, size.y);
    vec2 source = (homes.xy - 0.5) * aspect;
    vec2 target = (homes.zw - 0.5) * aspect;
    vec2 source_centre = (from_centres[group] - 0.5) * aspect;
    vec2 target_centre = (to_centres[group] - 0.5) * aspect;
    float orbit = 2.0 * PI * travel + group_index * 2.39996;
    float origin_angle = group_index * 2.39996;
    vec2 excursion = vec2(cos(orbit) - cos(origin_angle), sin(orbit) - sin(origin_angle));
    // The travelling flock is anchored to the detected highlights, never to
    // a generic ring at the centre of the screen.
    vec2 centre = mix(source_centre, target_centre, travel) + excursion * 0.16 * gather;
    // Gaussian scatter removes the rectangular footprint of the source image.
    // The random seed belongs to the particle, so the cloud never resamples.
    vec2 child_seed = fract(seed + generation * vec2(0.618034, 0.754878));
    float radius = mix(sqrt(-2.0 * log(max(seed.x, 0.00001))),
                       sqrt(-2.0 * log(max(child_seed.x, 0.00001))), born) * 0.19;
    float angle = seed.y * 2.0 * PI + travel * (1.4 + flock_seed.w) * 2.0 * PI + generation * 2.39996 * born;
    vec2 offset = turn(vec2(cos(angle), sin(angle)) * radius * vec2(1.2, 0.8), orbit);
    // Shared colour-flock motion, plus small independent eddies. Sprites stay
    // round: only their centres move, never an inverse-warped grid of tiles.
    vec2 flutter = vec2(sin(phase * 17.0 + homes.x * 137.0), cos(phase * 14.0 + homes.y * 193.0));
    vec2 position = mix(mix(source, target, travel), centre + offset + flutter * 0.025, gather);
    // The multiplying flock fans out to cover the page. Reflect the broad
    // swirling cloud at the page edges so grains stay on screen continuously.
    position += offset * 11.0 * storm * storm;
    vec2 at = position / aspect + 0.5;
    at = 1.0 - abs(mod(at, 2.0) - 1.0);
    vec2 screen = (transform * vec3(at * size, 1.0)).xy / surface_size;
    gl_Position = vec4(screen.x * 2.0 - 1.0, 1.0 - screen.y * 2.0, 0.0, 1.0);
    float spacing = sqrt(size.x * pixel_scale.x * size.y * pixel_scale.y / 65536.0);
    // Fine grains, approximately 1–3 physical pixels at 1080p.
    particle_diameter = max(1.15, spacing * mix(0.22, 0.55, seed.y)) * mix(1.0, 1.7, storm);
    gl_PointSize = particle_diameter + 1.0;
    particle_from = homes.xy; particle_to = homes.zw;
    particle_colour = mix(from_colours[group], to_colours[group], smoothstep(0.38, 0.64, progress));
    // Individual grains remain visible even when they overlap densely enough
    // to hide the photograph. This variation travels with each particle.
    particle_colour *= mix(1.0, 0.62 + flock_seed.w * 0.48, storm);
    particle_cloud = smoothstep(0.06, 0.28, phase) * (1.0 - smoothstep(0.72, 0.98, phase));
    particle_alpha = born * smoothstep(0.0, 0.025, phase) * (1.0 - smoothstep(0.998, 1.0, phase));
}
