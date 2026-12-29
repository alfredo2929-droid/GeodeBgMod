#ifdef GL_ES
precision mediump float;
#endif
varying vec2 v_texCoord;
varying vec4 v_color;
varying vec2 v_local;
varying vec2 v_screen;

uniform sampler2D CC_Texture0;
uniform sampler2D u_blur;
uniform vec2 u_size;   // dimensione del frame in punti
uniform vec2 u_dx;     // spostamento UV per 1 punto in X
uniform vec2 u_dy;     // spostamento UV per 1 punto in Y
uniform vec2 u_uvMax;
uniform float u_glass;
uniform float u_rim;
uniform float u_premult;
uniform float u_plate;

// alfa del pulsante a una distanza d (punti); fuori dal frame vale 0
float alphaAt(vec2 d) {
    vec2 p = v_local + d / u_size;
    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0) return 0.0;
    return texture2D(CC_Texture0, v_texCoord + u_dx * d.x + u_dy * d.y).a;
}

void main() {
    vec4 tex = texture2D(CC_Texture0, v_texCoord);
    if (tex.a < 0.01) discard;
    vec3 base = u_premult > 0.5 ? tex.rgb / tex.a : tex.rgb;

    // normale del bordo (verso l'esterno) per la rifrazione a lente
    vec2 n = vec2(alphaAt(vec2(-6.0, 0.0)) - alphaAt(vec2(6.0, 0.0)),
                  alphaAt(vec2(0.0, -6.0)) - alphaAt(vec2(0.0, 6.0)));
    float inner = min(min(alphaAt(vec2(2.0, 0.0)), alphaAt(vec2(-2.0, 0.0))),
                      min(alphaAt(vec2(0.0, 2.0)), alphaAt(vec2(0.0, -2.0))));
    float edge = clamp(1.0 - inner, 0.0, 1.0);

    vec2 wave = vec2(sin(v_local.y * 9.0), cos(v_local.x * 9.0)) * 0.003;
    vec2 uv = clamp(v_screen - n * 0.035 + wave, 0.0, 1.0);
    vec3 glass = texture2D(u_blur, uv * u_uvMax).rgb;
    glass = mix(glass, vec3(1.0), 0.14);
    glass += 0.10 * smoothstep(0.55, 1.0, v_local.y);

    // conserva icone: bianco, contorni scuri, giallo/oro
    float white = smoothstep(0.72, 0.92, min(base.r, min(base.g, base.b)));
    float dark = 1.0 - smoothstep(0.12, 0.30, max(base.r, max(base.g, base.b)));
    float gold = smoothstep(0.85, 0.97, base.r) * smoothstep(0.55, 0.75, base.g)
               * (1.0 - smoothstep(0.20, 0.45, base.b));
    float keep = max(white, max(dark, gold)) * (1.0 - u_plate);

    vec3 col = mix(base, glass, u_glass * (1.0 - keep));
    float light = 0.65 + 0.35 * dot(n, vec2(-0.707, 0.707));
    col += vec3(edge * u_rim * light);
    col = clamp(col, 0.0, 1.0);

    gl_FragColor = vec4(col * tex.a, tex.a) * v_color;
}
