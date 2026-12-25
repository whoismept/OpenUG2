uniform sampler2D uTex0;
varying vec2 vUV;
void main() {
    vec2 p=vUV;
    float inset=(1.0-p.y)*0.025;
    float dx=min(p.x-inset,1.0-inset-p.x)*265.0;
    if(dx<0.0) discard;
    float d=min(dx,min(p.y,1.0-p.y)*45.0);
    if(d<1.0) gl_FragColor=vec4(0.025,0.025,0.03,1.0);
    else if(d<3.0) gl_FragColor=vec4(vec3(p.y>0.5?0.38:0.12),1.0);
    else gl_FragColor=texture2D(uTex0,vec2(1.0-p.x,p.y));
}
