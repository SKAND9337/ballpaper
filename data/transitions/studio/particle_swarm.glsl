uniform sampler2D swarm_focus;
uniform vec2 to_centres[4];
uniform int focus_count;
uniform vec3 source_fill;
void main() {
    vec4 old = fitted(outgoing, previous_size, previous_fit, uv);
    vec4 next = incomingColor(uv);
    if (progress <= 0.0) { gl_FragColor = transitionOutput(old); return; }
    if (progress >= 1.0) { gl_FragColor = transitionOutput(next); return; }
    vec2 focus = texture2D(swarm_focus, uv).rg;
    // Only the actual source highlight lifts out. The rest of the outgoing
    // photograph stays intact while the swarm travels over it.
    old.rgb = mix(old.rgb, source_fill, focus.r * smoothstep(0.06, 0.30, progress));
    vec2 aspect = size / min(size.x, size.y);
    float distance_to_focus = 2.0;
    for (int i = 0; i < 4; ++i) {
        if (i < focus_count) {
            vec2 centre = to_centres[i];
            vec2 far_corner = max(centre, 1.0 - centre) * aspect;
            distance_to_focus = min(distance_to_focus, length((uv - centre) * aspect) / length(far_corner));
        }
    }
    // Exchange the image underneath the dense middle of the storm. It grows
    // from the landing highlights while particles obscure the reveal, ready
    // to emerge as the cloud contracts and settles onto those highlights.
    float radius = smoothstep(0.49, 0.65, progress) * 1.025;
    float reveal = (1.0 - smoothstep(radius - 0.012, radius + 0.012, distance_to_focus)) * step(0.49, progress);
    reveal = max(reveal, focus.g * smoothstep(0.48, 0.58, progress));
    gl_FragColor = transitionOutput(mix(old, next, reveal));
}
