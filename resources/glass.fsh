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

    float luminance = dot(base, vec3(0.299, 0.587, 0.114));
    vec3 neutral = vec3(luminance);
    vec3 glassWhite = clamp(neutral * 1.12 + vec3(0.08), 0.0, 1.0);
    vec3 color = mix(neutral, glassWhite, 0.72);

    gl_FragColor = vec4(color * tex.a, tex.a) * v_color;
}
