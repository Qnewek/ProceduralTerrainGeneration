#version 450 core
//Clouds over the drawn scene and the sky (Clouds::DrawOver, camera at or above the cloud base), blended as scene * a + rgb
//(glBlendFunc(GL_ONE, GL_SRC_ALPHA)). The sky has no clouds of its own then (Clouds::RenderSky skips them)

in vec2 ndc;
out vec4 FragColor;

#include "../common/bindings.glsl"
layout(binding = UNIT_CLOUD_IMAGE) uniform sampler2D cloudImage;     //Clouds::imageUnit, rgb = light, a = transmittance

void main()
{
    FragColor = texture(cloudImage, ndc * 0.5 + 0.5);
}
