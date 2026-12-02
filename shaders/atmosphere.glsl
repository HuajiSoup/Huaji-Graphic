// C++ FrameUniform 与这里的 std140 布局一致，共 176 字节。
layout(set = 0, binding = 0, std140) uniform Frame {
    mat4 lightVP;
    mat4 viewProjection;
    vec4 cameraTime; // xyz: 世界空间相机位置，w: 秒
    vec4 fog;        // 地雾密度、云密度、雾开关、阴影开关
    vec4 sun;        // xyz: 朝向太阳的单位向量
} frame;
layout(set = 0, binding = 1) uniform sampler2D shadowMap;

// 手动比较深度，使用最近邻采样，不要求深度格式支持线性过滤。
float shadowVisibility(vec3 world, float bias) {
    if (frame.fog.w < 0.5) return 1.0;
    vec4 clip = frame.lightVP * vec4(world, 1.0);
    vec3 p = clip.xyz / clip.w;
    vec2 uv = p.xy * 0.5 + 0.5; // 投影矩阵已经翻转 Y，此处不能再翻
    if (p.z <= 0.0 || p.z >= 1.0 || any(lessThan(uv, vec2(0))) ||
        any(greaterThan(uv, vec2(1)))) return 1.0;
    return p.z - bias <= texture(shadowMap, uv).r ? 1.0 : 0.0;
}
float surfaceShadow(vec3 world, vec3 normal) {
    if (frame.fog.w < 0.5) return 1.0;
    float bias = max(0.0006, 0.002 * (1.0 - dot(normal, frame.sun.xyz)));
    // 3x3 PCF：九次深度比较的平均，柔化锯齿边缘。
    float sum = 0.0;
    vec4 clip = frame.lightVP * vec4(world, 1.0);
    vec3 p = clip.xyz / clip.w;
    vec2 uv = p.xy * 0.5 + 0.5;
    if (p.z <= 0.0 || p.z >= 1.0 || any(lessThan(uv, vec2(0))) ||
        any(greaterThan(uv, vec2(1)))) return 1.0;
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            sum += p.z - bias <= texture(shadowMap, uv + vec2(x,y)*texel).r ? 1.0 : 0.0;
    return sum / 9.0;
}
float hash3(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}
float noise3(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f*f*(3.0-2.0*f);
    return mix(mix(mix(hash3(i), hash3(i+vec3(1,0,0)), f.x),
                   mix(hash3(i+vec3(0,1,0)), hash3(i+vec3(1,1,0)), f.x), f.y),
               mix(mix(hash3(i+vec3(0,0,1)), hash3(i+vec3(1,0,1)), f.x),
                   mix(hash3(i+vec3(0,1,1)), hash3(i+vec3(1,1,1)), f.x), f.y), f.z);
}
float densityAt(vec3 p) {
    if (p.y < 0.0 || p.y > 8.5) return 0.0;
    vec3 wind = vec3(frame.cameraTime.w * 0.13, 0, frame.cameraTime.w * 0.07);
    vec3 q = (p - wind) * vec3(0.28, 0.5, 0.28);
    float fbm = 0.65 * noise3(q) + 0.35 * noise3(q*2.03 + vec3(7.1));
    float ground = frame.fog.x * exp(-p.y * 1.25) * (0.4 + 1.6*fbm);
    // 云层高于轨迹相机，避免相机一启动就浸在整片白云中。
    float layer = smoothstep(4.8,5.4,p.y) * (1.0-smoothstep(7.0,8.5,p.y));
    float clouds = frame.fog.y * layer * smoothstep(0.50,0.75,fbm);
    return ground + clouds;
}

// 从相机到可见表面（或天空远点）进行单次散射近似。
// 前向累积：L += T * (1-exp(-density*ds)) * source；T *= exp(-density*ds)。
vec3 applyAtmosphere(vec3 background, vec3 ray, float distanceToSurface) {
    if (frame.fog.z < 0.5) return background;
    const int STEPS = 24;
    float distanceToMarch = min(distanceToSurface, 32.0);
    float ds = distanceToMarch / float(STEPS);
    vec3 scattered = vec3(0);
    float transmittance = 1.0;
    for (int i = 0; i < STEPS; ++i) {
        vec3 p = frame.cameraTime.xyz + ray * ((float(i)+0.5)*ds);
        float density = densityAt(p);
        if (density < 0.0001) continue;
        float stepT = exp(-density*ds);
        float visibility = shadowVisibility(p, 0.001);
        float forwardLobe = 0.65 + 0.35*pow(max(dot(ray,frame.sun.xyz),0.0),4.0);
        vec3 source = vec3(0.36,0.43,0.52) +
                      vec3(0.72,0.67,0.56) * visibility * forwardLobe;
        scattered += transmittance * (1.0-stepT) * source;
        transmittance *= stepT;
        if (transmittance < 0.01) break;
    }
    return background * transmittance + scattered;
}
