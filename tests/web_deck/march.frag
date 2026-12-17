// WebGL takes no int where a float is expected, so the export rewrites the
// literals. It must leave alone those of id and steps, and those only.
uniform float shift;

float scene(vec2 p, out int id) {
    float a = length(p - vec2(shift, 0)) - 0.3, b = length(p + vec2(0.6, 0)) - 0.2;
    id = a < b ? 1 : 2;
    return min(a, b);
}

float march(vec2 o, vec2 d, out int id, out int steps) {
    float t = 0;
    id = 0;
    for (steps = 0; steps < 40; steps++) {
        int k;
        float s = scene(o + t*d, k);
        if (s < 0.002) { id = k; break; }
        t += s;
        if (t > 4) break;
    }
    return t;
}

void main() {
    vec2 p = 2*gl_FragCoord.xy/iResolution - 1;
    int hit, jumps; // other names, so each function is read on its own
    float t = march(vec2(-1.5, p.y), vec2(1, 0), hit, jumps);
    vec3 c = hit == 1 ? vec3(0.9, 0.35, 0.3) : hit == 2 ? vec3(0.3, 0.5, 0.9) : vec3(1);
    fragColor = vec4(c*(1 - 0.02*float(jumps)), 1);
    if (p.x < t - 1.5) fragColor.rgb = mix(fragColor.rgb, vec3(1), 0.5);
}
