attribute vec4 a_position;
attribute vec2 a_texCoord;
attribute vec4 a_color;
varying vec2 v_texCoord;
varying vec4 v_color;
varying vec2 v_local;
varying vec2 v_screen;
uniform vec2 u_offset;
uniform vec2 u_size;

void main() {
    gl_Position = CC_MVPMatrix * a_position;
    v_texCoord = a_texCoord;
    v_color = a_color;
    v_local = (a_position.xy - u_offset) / u_size;
    v_screen = gl_Position.xy / gl_Position.w * 0.5 + 0.5;
}
