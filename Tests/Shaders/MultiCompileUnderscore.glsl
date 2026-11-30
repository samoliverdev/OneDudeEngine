#pragma BeginPassDef
    Name MainPass
    MultiCompile _ FOO_ON
    RenderPass Forward
#pragma EndPassDef

#if defined(FOO) || defined(ON)
#error FOO_ON must remain a single keyword
#endif

#ifdef VERTEX
void main(){
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
}
#endif

#ifdef FRAGMENT
layout(location = 0) out vec4 color;

void main(){
#ifdef FOO_ON
    color = vec4(1.0);
#else
    color = vec4(0.0);
#endif
}
#endif
