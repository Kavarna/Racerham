#version 450

layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec2 inTextureCoordinates;

layout(location = 0) out vec4 outColor;

layout(push_constant) uniform ObjectIndex
{
    uint objectIndex;
    uint materialIndex;
} PushConstant;

layout(std140, set = 0, binding = 2) uniform SceneBuffer {
    vec3 color;
    float pad0;
    vec3 ambient;
    float pad1;
    vec3 direction;
} sceneBuffer;

/* Same as MaterialManager::ShaderMaterial */
struct Material
{
    vec4 color;
    float textureLeft;
    float textureRight;
    float textureBottom;
    uint mask;
};

layout(std140, set = 0, binding = 3) readonly buffer Materials
{
    Material materials[];
} materialsBuffer;

layout(set = 0, binding = 4) uniform sampler2D atlastTexture;

vec2 atlasUV(vec2 uv, vec2 uvMin, vec2 uvMax)
{
    return uvMin + uv * (uvMax - uvMin);
}

void main()
{
    vec3 normal = normalize(inNormal);
    vec4 color = vec4(1.0);
    const int MATERIAL_HAS_TEXTURE = (1 << 0);

    Material mat = materialsBuffer.materials[PushConstant.materialIndex];
    if ((mat.mask & MATERIAL_HAS_TEXTURE) != 0)
    {
        vec2 uv = atlasUV(inTextureCoordinates, vec2(mat.textureLeft, 0), vec2(mat.textureRight, mat.textureBottom));
        color = texture(atlastTexture, uv);
    }
    else
    {
        color = mat.color;
    }

    vec3 lightAmount = vec3(dot(normal, sceneBuffer.direction));
    lightAmount = clamp(lightAmount, sceneBuffer.ambient.xyz, vec3(1.0)) * sceneBuffer.color;

    outColor = color * vec4(lightAmount, 1.0);
}
