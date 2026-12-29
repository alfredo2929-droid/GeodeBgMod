#ifdef GL_ES
precision mediump float;
#endif
varying vec2 v_texCoord;
varying vec4 v_color;
uniform sampler2D CC_Texture0;

void main() {
    vec4 tex = texture2D(CC_Texture0, v_texCoord);
    float alpha = max(tex.a, 0.0001);
    vec3 base = tex.rgb / alpha;

    float cool = smoothstep(0.025, 0.20, max(base.g, base.b) - base.r);
    float white = smoothstep(0.72, 0.92, min(base.r, min(base.g, base.b)));
    float gold = smoothstep(0.78, 0.96, base.r)
               * smoothstep(0.48, 0.72, base.g)
               * (1.0 - smoothstep(0.18, 0.40, base.b));
    float glassAmount = cool * (1.0 - max(white, gold));

    float luminance = dot(base, vec3(0.299, 0.587, 0.114));
    vec3 desaturated = mix(base, vec3(luminance), 0.18);
    vec3 glassTint = mix(desaturated, vec3(0.84, 0.92, 1.0), 0.24);
    vec3 color = mix(base, glassTint, glassAmount);

    gl_FragColor = vec4(color * tex.a, tex.a) * v_color;
}
