package com.margelo.nitro.app.shaderbackdrop

/** The same image as iOS's `BackdropShader.swift`, in AGSL: change both together. */
internal const val BACKDROP_SHADER = """
  uniform float4 frame; // size, time, pulse
  uniform float3 mood; // energy, hue, gloom
  uniform float4 ripples[8]; // x, y, age, strength

  float hash(float2 p) {
    p = fract(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
  }

  float noise(float2 p) {
    float2 cell = floor(p);
    float2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(cell), hash(cell + float2(1.0, 0.0)), f.x),
               mix(hash(cell + float2(0.0, 1.0)), hash(cell + float2(1.0, 1.0)), f.x), f.y);
  }

  float fbm(float2 p) {
    float sum = 0.0;
    float amplitude = 0.5;
    for (int octave = 0; octave < 4; octave++) {
      sum += amplitude * noise(p);
      p = float2(p.x * 1.6 - p.y * 1.2, p.x * 1.2 + p.y * 1.6) + 3.1;
      amplitude *= 0.5;
    }
    return sum;
  }

  float3 palette(float t, float hue) {
    return 0.5 + 0.5 * cos(6.28318 * (t + hue + float3(0.0, 0.33, 0.62)));
  }

  half4 main(float2 position) {
    float2 size = frame.xy;
    float time = frame.z;
    float pulse = frame.w;
    float energy = mood.x;
    float hue = mood.y;
    float gloom = mood.z;

    float2 p = (position - 0.5 * size) / size.y;
    p *= 1.0 - 0.06 * pulse;

    float shock = 0.0;
    for (int i = 0; i < 8; i++) {
      float4 r = ripples[i];
      float2 away = p - (r.xy - 0.5) * float2(size.x / size.y, 1.0);
      float span = length(away) + 0.0001;
      float front = span - r.z * 0.7;
      float ring = exp(-front * front * 220.0) * exp(-r.z * 2.6) * r.w;
      p -= away / span * ring * 0.09;
      shock += ring;
    }

    float drift = time * (0.08 + 0.10 * energy);
    float2 warp = float2(fbm(p * 2.1 + drift), fbm(p * 2.1 + float2(5.2, 1.3) - drift));
    float cloud = fbm(p * 2.4 + 2.6 * warp + float2(0.0, drift));

    float3 color = palette(cloud * 0.7 + warp.x * 0.5, hue) * pow(cloud, 1.7);
    color *= 1.15 + 1.6 * energy + 1.1 * pulse;

    float angle = atan(p.x, p.y + 0.95);
    float ray = pow(noise(float2(angle * 11.0, time * 0.35)), 3.0);
    color += palette(0.25 + warp.y * 0.3, hue) * ray * (0.10 + 0.55 * energy + 0.4 * pulse);
    color += palette(0.55, hue) * shock * 0.9 + float3(shock * shock * 0.5);

    color *= 1.0 - 0.75 * dot(p, p);
    float luminance = dot(color, float3(0.3, 0.59, 0.11));
    color = mix(color, float3(luminance) * float3(0.5, 0.55, 0.75) * 0.55, gloom);
    color += (hash(position + fract(time) * 61.0) - 0.5) * 0.02;
    return half4(half3(clamp(color, 0.0, 1.0)), 1.0);
  }
"""
