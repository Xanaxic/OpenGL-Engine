#version 330 core

layout(location = 0) out int gObjectId;

uniform int uObjectId;

void main() {
    gObjectId = uObjectId;
}
