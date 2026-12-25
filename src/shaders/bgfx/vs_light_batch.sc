// license:GPLv3+

$input a_position, a_normal
$output v_tablePos, v_texcoord0

// Several bulb lights at once: same as vs_light.sc, a_normal.x being the index of the light (stereo only)

#include "common.sh"

uniform mat4 matRotViewProj[2];
uniform vec4 cameraPosWorld[2];

void main()
{
	v_tablePos = a_position.xyz;
	v_texcoord0 = vec2(a_normal.x, 0.0);
	gl_Layer = gl_InstanceID;
	const vec3 wpos_rel = a_position.xyz - cameraPosWorld[gl_InstanceID].xyz;
	gl_Position = mul(matRotViewProj[gl_InstanceID], vec4(wpos_rel, 1.0));
}
