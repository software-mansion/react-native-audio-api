/// Compiled at runtime, so the module needs no Metal library resource. Android's
/// `BackdropShader.kt` holds the same image in AGSL: change both together.
let backdropShaderSource = """
  #include <metal_stdlib>
  using namespace metal;

  vertex float4 backdropVertex(uint id [[vertex_id]]) {
    float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
  }

  static float hash(float2 p) {
    p = fract(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
  }

  static float noise(float2 p) {
    float2 cell = floor(p);
    float2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(cell), hash(cell + float2(1, 0)), f.x),
               mix(hash(cell + float2(0, 1)), hash(cell + float2(1, 1)), f.x), f.y);
  }

  static float fbm(float2 p) {
    float sum = 0.0;
    float amplitude = 0.5;
    for (int octave = 0; octave < 4; octave++) {
      sum += amplitude * noise(p);
      p = float2(p.x * 1.6 - p.y * 1.2, p.x * 1.2 + p.y * 1.6) + 3.1;
      amplitude *= 0.5;
    }
    return sum;
  }

  static float3 palette(float t, float hue) {
    return 0.5 + 0.5 * cos(6.28318 * (t + hue + float3(0.0, 0.33, 0.62)));
  }

  // u[0]: size, time, pulse. u[1]: energy, hue, gloom. u[2...]: ripples (x, y, age, strength).
  fragment float4 backdropFragment(float4 position [[position]], constant float4 *u [[buffer(0)]]) {
    float2 size = u[0].xy;
    float time = u[0].z;
    float pulse = u[0].w;
    float energy = u[1].x;
    float hue = u[1].y;
    float gloom = u[1].z;

    float2 p = (position.xy - 0.5 * size) / size.y;
    p *= 1.0 - 0.06 * pulse;

    float shock = 0.0;
    for (int i = 0; i < 8; i++) {
      float4 r = u[2 + i];
      float2 away = p - (r.xy - 0.5) * float2(size.x / size.y, 1.0);
      float distance = length(away) + 1e-4;
      float front = distance - r.z * 0.7;
      float ring = exp(-front * front * 220.0) * exp(-r.z * 2.6) * r.w;
      p -= away / distance * ring * 0.09;
      shock += ring;
    }

    float drift = time * (0.08 + 0.10 * energy);
    float2 warp = float2(fbm(p * 2.1 + drift), fbm(p * 2.1 + float2(5.2, 1.3) - drift));
    float cloud = fbm(p * 2.4 + 2.6 * warp + float2(0.0, drift));

    float3 color = palette(cloud * 0.7 + warp.x * 0.5, hue) * pow(cloud, 1.7);
    color *= 1.15 + 1.6 * energy + 1.1 * pulse;

    float angle = atan2(p.x, p.y + 0.95);
    float ray = pow(noise(float2(angle * 11.0, time * 0.35)), 3.0);
    color += palette(0.25 + warp.y * 0.3, hue) * ray * (0.10 + 0.55 * energy + 0.4 * pulse);
    color += palette(0.55, hue) * shock * 0.9 + shock * shock * 0.5;

    color *= 1.0 - 0.75 * dot(p, p);
    float luminance = dot(color, float3(0.3, 0.59, 0.11));
    color = mix(color, float3(luminance) * float3(0.5, 0.55, 0.75) * 0.55, gloom);
    // Dithers away the banding that dark gradients show in compressed video.
    color += (hash(position.xy + fract(time) * 61.0) - 0.5) * 0.02;
    return float4(color, 1.0);
  }
  """
