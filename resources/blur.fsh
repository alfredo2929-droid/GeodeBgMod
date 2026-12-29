#ifdef GL_ES
precision mediump float;
#endif
varying vec2 v_texCoord;
uniform sampler2D CC_Texture0;
uniform vec2 u_step;

void main() {
    vec3 c = texture2D(CC_Texture0, v_texCoord).rgb * 0.227027;
    c += texture2D(CC_Texture0, v_texCoord + u_step * 1.384615).rgb * 0.316216;
    c += texture2D(CC_Texture0, v_texCoord - u_step * 1.384615).rgb * 0.316216;
    c += texture2D(CC_Texture0, v_texCoord + u_step * 3.230769).rgb * 0.070270;
    c += texture2D(CC_Texture0, v_texCoord - u_step * 3.230769).rgb * 0.070270;
    gl_FragColor = vec4(c, 1.0);
}
