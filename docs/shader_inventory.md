# Shader Inventory

## Active shaders

- `assets/shaders/scene/basic_mesh.vert`
- `assets/shaders/scene/basic_mesh.frag`

## Legacy shader pool pending migration

- `src/shaders/10.*` -> future `assets/shaders/shadow/`
- `src/shaders/6.*` -> future `assets/shaders/post_process/`
- `src/shaders/7.*` -> future `assets/shaders/post_process/`
- `src/shaders/skybox.*` -> future `assets/shaders/environment/`
- `src/shaders/sunShader.*` -> future `assets/shaders/environment/`
- `src/shaders/Vertex_*.shader` and `src/shaders/Frag_*.shader` -> future `assets/shaders/scene/`

## Legacy cleanup already applied

- `src/shaders/3.1.3. shadow_mapping_depth.gs` -> `src/shaders/3.1.3.shadow_mapping_depth.gs`
- tutorial-style numeric prefixes still remain across the folder
