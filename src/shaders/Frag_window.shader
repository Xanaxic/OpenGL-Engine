#version 330 core
out vec4 FragColor;

in vec2 TexCoords;

uniform sampler2D texture1;
uniform vec3 newColor;
uniform float threshold;

void main()
{    
    vec4 texColor = texture(texture1, TexCoords);
    // 计算纹理颜色和黑色之间的亮度差异
    float brightness = texColor.r * 0.299 + texColor.g * 0.587 + texColor.b * 0.114;
    // 如果亮度低于一定阈值，我们认为它是黑色，保持不变
    if(brightness < threshold) {
        FragColor = texColor; // 保持原色
    } else {
        FragColor = vec4(newColor, texColor.a); // 替换颜色，保持原有的透明度
    }
}