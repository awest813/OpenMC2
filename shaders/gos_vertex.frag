//#version 300 es

#define PREC highp

in PREC vec4 Color;
in PREC vec2 Texcoord;
in PREC float FogValue;
in PREC vec3 Specular;

layout (location=0) out PREC vec4 FragColor;

#ifdef ENABLE_TEXTURE1
uniform sampler2D tex1;
#endif
uniform sampler2D tex2;
uniform sampler2D tex3;

uniform PREC vec4 fog_color;
uniform PREC vec4 specular_scale; // 1 or 0: gos_State_Specular

void main(void)
{
    PREC vec4 c = Color.bgra; // 0xAARRGGBB in memory, as in gos_tex_vertex.frag
#ifdef ENABLE_TEXTURE1
    c *= texture(tex1, Texcoord);
#endif
	// as Direct3D does it: added to the textured colour, before the fog
	c.rgb = min(c.rgb + Specular * specular_scale.rgb, vec3(1.0));

	if(fog_color.x>0.0 || fog_color.y>0.0 || fog_color.z>0.0 || fog_color.w>0.0)
		c.rgb = mix(fog_color.rgb, c.rgb, FogValue);
    FragColor = c;
}

