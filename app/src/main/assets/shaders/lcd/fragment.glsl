// Adapted from mGBA (third_party/mgba/res/shaders/lcd.shader/lcd.fs), by Dominus Iniquitatis.
// mGBA is MPL-2.0: https://github.com/mgba-emu/mgba
precision mediump float;
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#endif

uniform sampler2D tex;
uniform vec2 texSize;
uniform vec2 outputSize;    // the picture's size in screen pixels
varying vec2 texCoord;

uniform float boundBrightness;

// Drawn straight at screen size, never prescaled and shrunk: each screen pixel belongs to one game pixel, and every
// game pixel gets a line of the same whole number of screen pixels on its left and top. So the grid stays even when
// the scale is not a whole number; only the lit part of a cell is a screen pixel wider now and then.
void main() {
    vec2 scale = outputSize / texSize;              // screen pixels per game pixel
    vec2 pixel = floor(texCoord * outputSize);
    vec2 cell = floor((pixel + 0.51) / scale);      // the game pixel under this screen pixel's centre
    vec2 into = pixel - ceil(cell * scale - 0.51);  // how many screen pixels past that game pixel's first one
    vec2 line = floor(scale / 3.0 + 0.49);          // a third of a game pixel, in whole screen pixels

    vec4 color = cc(texture2D(tex, (cell + 0.5) / texSize));

    if (into.x < line.x || into.y < line.y) {
        color.rgb *= boundBrightness;
    }

    gl_FragColor = color;
}
