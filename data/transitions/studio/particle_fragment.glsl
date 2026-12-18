varying vec2 particle_from, particle_to;
varying vec3 particle_colour;
varying float particle_cloud, particle_alpha, particle_diameter;
void main() {
    float distance_px = length(gl_PointCoord - 0.5) * (particle_diameter + 1.0);
    float coverage = 1.0 - smoothstep(particle_diameter * 0.5 - 0.5, particle_diameter * 0.5 + 0.5, distance_px);
    vec4 colour = mix(fitted(outgoing, previous_size, previous_fit, particle_from), incomingColor(particle_to),
                      smoothstep(0.38, 0.64, progress));
    colour.rgb = mix(colour.rgb, particle_colour, particle_cloud * 0.85);
    float alpha = coverage * particle_alpha * opacity;
    gl_FragColor = vec4(colour.rgb * alpha, colour.a * alpha);
}
