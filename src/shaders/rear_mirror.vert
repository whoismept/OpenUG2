attribute vec2 aPosition, aUV;
varying vec2 vUV;
void main() { vUV=aUV; gl_Position=vec4(aPosition,0.0,1.0); }
