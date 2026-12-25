// license:GPLv3+

$input v_tablePos, v_texcoord0

// Several bulb lights at once: same as fs_light.sc without shadows nor clipping, the settings of each light being in an array

#include "common.sh"

uniform vec4 lightBatch[128]; // For each light: lightCenter_maxRange, lightColor_intensity, lightColor2_falloff_power, blend_modulate_vs_add

EARLY_DEPTH_STENCIL void main()
{
    const int light = int(v_texcoord0.x + 0.5) * 4; // The same for the whole triangle
    const vec4 lightCenter_maxRange = lightBatch[light];
    const vec4 lightColor_intensity = lightBatch[light + 1];
    const vec4 lightColor2_falloff_power = lightBatch[light + 2];
    const float blend_modulate_vs_add = lightBatch[light + 3].x;
    const float len = length(v_tablePos - lightCenter_maxRange.xyz) * lightCenter_maxRange.w;
    const float atten = pow(1.0 - saturate(len), lightColor2_falloff_power.w);
    const vec3 lcolor = mix(lightColor2_falloff_power.xyz, lightColor_intensity.xyz, sqrt(len));
    gl_FragColor.rgb = lcolor * (-blend_modulate_vs_add * atten * lightColor_intensity.w);
    gl_FragColor.a = 1.0 / blend_modulate_vs_add - 1.0;
}
