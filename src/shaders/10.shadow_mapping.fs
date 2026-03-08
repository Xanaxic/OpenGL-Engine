#version 410 core
out vec4 FragColor;
out vec4 BrightColor;

in VS_OUT {
    vec3 FragPos;
    vec3 Normal;
    vec2 TexCoords;
    vec3 TangentLightDir;
    vec3 TangentViewDir;
    vec3 TangentFragPos;
} fs_in;

struct Light {
    vec3 Position;
    vec3 Color;
};

uniform sampler2D diffuseTexture;
uniform sampler2D normalMap;
uniform sampler2DArray shadowMap;
uniform sampler2D heightMap; // 置换高度图

uniform vec3 lightDir;
uniform vec3 viewPos;
uniform float farPlane;
uniform float nearPlane; // 新增：近平面
uniform float lightIntensity; // 光照强度
uniform vec3 dynamicLightColor; // 动态光照颜色
uniform Light lights[16]; // 点光源数组

uniform mat4 view;

layout (std140) uniform LightSpaceMatrices
{
    mat4 lightSpaceMatrices[16];
};
uniform float cascadePlaneDistances[16];
uniform int cascadeCount; // number of frusta - 1

float ShadowCalculation(vec3 fragPosWorldSpace)
{
    // select cascade layer
    vec4 fragPosViewSpace = view * vec4(fragPosWorldSpace, 1.0);
    float depthValue = abs(fragPosViewSpace.z);

    int layer = -1;
    for (int i = 0; i < cascadeCount; ++i)
    {
        if (depthValue < cascadePlaneDistances[i])
        {
            layer = i;
            break;
        }
    }
    if (layer == -1)
    {
        layer = cascadeCount;
    }

    vec4 fragPosLightSpace = lightSpaceMatrices[layer] * vec4(fragPosWorldSpace, 1.0);
    // perform perspective divide
    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    // transform to [0,1] range
    projCoords = projCoords * 0.5 + 0.5;

    // get depth of current fragment from light's perspective
    float currentDepth = projCoords.z;

    // keep the shadow at 0.0 when outside the far_plane region of the light's frustum.
    if (currentDepth > 1.0)
    {
        return 0.0;
    }

    // calculate bias (based on depth map resolution and slope)
    vec3 normal = normalize(fs_in.Normal);
    float bias = max(0.002 * (1.0 - dot(normal, lightDir)), 0.0002);
    const float biasModifier = 0.5f;
    if (layer == cascadeCount)
    {
        bias *= 1 / (farPlane * biasModifier);
    }
    else
    {
        bias *= 1 / (cascadePlaneDistances[layer] * biasModifier);
    }

    // PCF
    float shadow = 0.0;
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));
    for(int x = -1; x <= 1; ++x)
    {
        for(int y = -1; y <= 1; ++y)
        {
            float pcfDepth = texture(shadowMap, vec3(projCoords.xy + vec2(x, y) * texelSize, layer)).r;
            shadow += (currentDepth - bias) > pcfDepth ? 1.0 : 0.0;
        }
    }
    shadow /= 9.0;

    return shadow;
}

void main()
{   
    vec3 viewDir = normalize(fs_in.TangentViewDir - fs_in.TangentFragPos);
    vec2 texCoords = fs_in.TexCoords;

    vec4 texColor = texture(diffuseTexture, texCoords);
    float alpha = texColor.a; // Extract the alpha value

    // Check if the alpha is below a threshold (e.g., 0.5)
    if (alpha < 0.5)
        discard; // Discard the fragment, making it transparent

    vec3 color = texColor.rgb;
    // 从法线贴图中获取法线，并将其转换到 [-1, 1] 范围
    vec3 normalMap = texture(normalMap, texCoords).rgb;
    normalMap = normalize(normalMap * 2.0 - 1.0); // this normal is in tangent space

    vec3 lightColor = vec3(1.0) * lightIntensity;

    // ambient
    vec3 ambient = 0.3 * color * lightIntensity;
    
    // diffuse and specular for directional light
    vec3 dirLightDir = normalize(fs_in.TangentLightDir - fs_in.TangentFragPos);
    float diff = max(dot(dirLightDir, normalMap), 0.0);
    vec3 diffuse = diff * lightColor;
    
    vec3 reflectDir = reflect(-dirLightDir, normalMap);
    vec3 halfwayDir = normalize(dirLightDir + viewDir);
    float spec = pow(max(dot(normalMap, halfwayDir), 0.0), 64.0);
    vec3 specular = spec * lightColor;

    // calculate shadow for directional light
    float shadow = ShadowCalculation(fs_in.FragPos);

    // point lighting
    vec3 pointLight = vec3(0.0);
    for(int i = 0; i < 16; i++)
    {
        // diffuse
        vec3 lightDir = normalize(lights[i].Position - fs_in.FragPos);
        float diff = max(dot(lightDir, normalMap), 0.0);
        vec3 diffuse = lights[i].Color * diff; // 点光源的漫反射
        
        // attenuation (use quadratic as we have gamma correction)
        float distance = length(fs_in.FragPos - lights[i].Position);
        float attenuation = 1.0 / (distance * distance);
        vec3 result = diffuse * attenuation;
        pointLight += result;
    }

    // combine results
    vec3 lighting = ambient + (1.0 - shadow) * (diffuse + specular) + pointLight;    
    
    FragColor = vec4(lighting * color, 1.0);

    // check whether result is higher than some threshold, if so, output as bloom threshold color
    float brightness = dot(lighting, vec3(0.2126, 0.7152, 0.0722));
    if(brightness > 1.0)
        BrightColor = vec4(FragColor.rgb, 1.0);
    else
        BrightColor = vec4(0.0, 0.0, 0.0, 1.0);
}
