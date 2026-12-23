/// Compiled at runtime, so the module needs no Metal library resource.
///
/// One unit is the globe's radius, and the globe's centre is the origin. The glass, the table and
/// the snow are intersected analytically; only the village and the base are marched.
let snowGlobeShaderSource = """
  #include <metal_stdlib>
  using namespace metal;

  constant float baseTop = -0.70;
  constant float tableY = -1.36;
  constant float groundY = -0.46;
  constant float3 moon = float3(-0.52, 0.68, 0.52);
  constant float3 starPosition = float3(0.0, 0.47, 0.0);
  /// The village: x, z, half width, wall height. The first one is the church.
  constant float4 buildings[4] = {
    float4(0.05, 0.50, 0.085, 0.20), float4(0.52, -0.06, 0.13, 0.17),
    float4(-0.04, -0.54, 0.12, 0.20), float4(-0.52, 0.06, 0.12, 0.16),
  };
  constant float2 buildingTurns[4] = {
    float2(0.995, 0.10), float2(0.88, 0.475), float2(0.98, -0.199), float2(0.90, -0.436),
  };
  /// Small pines: x, z, height.
  constant float3 pines[4] = {
    float3(0.37, 0.40, 0.30), float3(-0.34, 0.42, 0.24),
    float3(-0.40, -0.38, 0.33), float3(0.38, -0.42, 0.28),
  };

  struct Uniforms {
    float2 size;
    float time;
    float swirl;
    float2 tilt;
    float keyAngle;
    float turn;
    float spin;
    float fall;
    float glow;
    float unused;
    float4 windows[2];
  };

  vertex float4 snowGlobeVertex(uint id [[vertex_id]]) {
    float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
  }

  static float hash(float2 p) {
    p = fract(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
  }

  static float2 rotate(float2 p, float2 cosSin) {
    return float2(p.x * cosSin.x - p.y * cosSin.y, p.x * cosSin.y + p.y * cosSin.x);
  }

  static float2 turned(float angle) { return float2(cos(angle), sin(angle)); }

  /// Entry and exit distances, or entry > exit for a miss.
  static float2 hitSphere(float3 origin, float3 ray, float radius) {
    float b = dot(origin, ray);
    float h = b * b - dot(origin, origin) + radius * radius;
    if (h < 0.0) return float2(1.0, -1.0);
    h = sqrt(h);
    return float2(-b - h, -b + h);
  }

  static float box(float3 p, float3 size) {
    float3 q = abs(p) - size;
    return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
  }

  static float disc(float3 p, float radius, float halfHeight, float round) {
    float2 q = float2(length(p.xz) - radius, abs(p.y) - halfHeight) + round;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - round;
  }

  static float pine(float3 p, float height) {
    float up = p.y / height;
    float tier = fract(up * 4.0);
    float radius = height * 0.40 * (1.02 - up) * (1.12 - 0.42 * tier);
    return max((length(p.xz) - radius) * 0.55, max(p.y - height, -p.y));
  }

  static float3 toBuilding(float3 p, int index) {
    float4 b = buildings[index];
    p -= float3(b.x, groundY, b.y);
    p.xz = rotate(p.xz, buildingTurns[index]);
    return p;
  }

  static float building(float3 p, int index) {
    float width = buildings[index].z;
    float wall = buildings[index].w;
    float depth = width * (index == 0 ? 1.55 : 1.2);
    float walls = box(p - float3(0, wall * 0.5, 0), float3(width, wall * 0.5, depth));
    float3 q = p - float3(0, wall, 0);
    float steep = index == 0 ? 0.80 : 0.66;
    float slope = dot(float2(abs(q.x), q.y), float2(steep, sqrt(1.0 - steep * steep)));
    float roof = max(slope - width * 1.2 * steep, max(-q.y - 0.012, abs(q.z) - depth * 1.12));
    float d = min(walls, roof);
    if (index == 0) {
      float3 t = p - float3(0, 0, depth * 0.95);
      d = min(d, box(t - float3(0, 0.19, 0), float3(0.052, 0.19, 0.052)));
      float spire = max(dot(float2(max(abs(t.x), abs(t.z)), t.y - 0.38), float2(0.94, 0.34)) - 0.062, 0.37 - t.y);
      d = min(d, spire);
    } else {
      d = min(d, box(p - float3(width * 0.5, wall + width * 0.75, -depth * 0.4), float3(0.022, 0.07, 0.022)));
    }
    return d;
  }

  static float ground(float3 p) {
    return p.y - groundY - 0.022 * sin(p.x * 5.0 + 1.0) * cos(p.z * 4.3) + 0.05 * dot(p.xz, p.xz);
  }

  /// Distance and what was hit: 0 snow, 1 the big tree, 2 a small pine, 3 the star, 4+ a building.
  static float2 village(float3 p) {
    float2 hit = float2(ground(p) * 0.9, 0.0);
    float tree = pine(p - float3(0, groundY, 0), 0.90);
    if (tree < hit.x) hit = float2(tree, 1.0);
    float star = length(p - starPosition) - 0.035;
    if (star < hit.x) hit = float2(star, 3.0);
    // The fold of the four quarters would break the distances, so all are checked.
    for (int i = 0; i < 4; i++) {
      float d = pine(p - float3(pines[i].x, groundY - 0.02, pines[i].y), pines[i].z);
      if (d < hit.x) hit = float2(d, 2.0);
      d = building(toBuilding(p, i), i);
      if (d < hit.x) hit = float2(d, 4.0 + float(i));
    }
    return hit;
  }

  static float3 villageNormal(float3 p) {
    float2 e = float2(0.0025, -0.0025);
    return normalize(e.xyy * village(p + e.xyy).x + e.yyx * village(p + e.yyx).x +
                     e.yxy * village(p + e.yxy).x + e.xxx * village(p + e.xxx).x);
  }

  static float windowLevel(constant Uniforms &u, int index) {
    return u.windows[index / 4][index % 4];
  }

  /// Fairy lights of the big tree: colour and brightness of the nearest one.
  static float3 fairyLights(float3 p, constant Uniforms &u) {
    float row = floor((p.y - groundY) * 13.0);
    float count = max(3.0, floor(15.0 * (1.0 - row / 12.5)));
    float around = (atan2(p.z, p.x) / 6.28318 + 0.5) * count + 0.5 * fmod(row, 2.0);
    float id = hash(float2(fmod(floor(around), count) + 3.0, row + 7.0));
    float radius = length(p.xz);
    float2 away = float2((fract(around) - 0.5) / count * 6.28318 * radius, (fract((p.y - groundY) * 13.0) - 0.5) / 13.0);
    float3 color = id < 0.4 ? float3(1.0, 0.72, 0.30) : id < 0.7 ? float3(1.0, 0.22, 0.14) : float3(0.35, 0.75, 1.0);
    float twinkle = 0.65 + 0.35 * sin(u.time * (1.0 + 2.0 * id) + id * 40.0);
    float level = twinkle + 1.3 * u.glow;
    float d = length(away);
    return color * level * (smoothstep(0.014, 0.006, d) * 2.6 + exp(-d * 60.0) * 0.9);
  }

  static float3 shadeVillage(float3 p, float3 ray, float material, float3 light, constant Uniforms &u) {
    float3 n = villageNormal(p);
    if (material == 3.0) return float3(1.0, 0.86, 0.5) * 2.4;

    float3 snow = float3(0.80, 0.88, 1.0);
    float covered = smoothstep(0.35, 0.6, n.y);
    float3 albedo = snow;
    float3 emitted = 0.0;
    if (material == 1.0) {
      float frost = smoothstep(0.24, 0.02, fract((p.y - groundY) / 0.90 * 4.0) + 0.10 * sin(atan2(p.z, p.x) * 9.0 + p.y * 20.0));
      albedo = mix(float3(0.025, 0.17, 0.085), snow, frost * 0.7);
      emitted = fairyLights(p, u);
    } else if (material == 2.0) {
      albedo = mix(float3(0.05, 0.22, 0.16), snow, 0.45 * covered);
    } else if (material >= 4.0) {
      int index = int(material) - 4;
      float3 q = toBuilding(p, index);
      float3 facing = n;
      facing.xz = rotate(facing.xz, buildingTurns[index]);
      float wall = buildings[index].w;
      float width = buildings[index].z;
      float3 paint[4] = {
        float3(0.62, 0.50, 0.42), float3(0.52, 0.13, 0.09), float3(0.24, 0.36, 0.42), float3(0.60, 0.36, 0.14)
      };
      albedo = mix(paint[index], snow, covered);
      if (abs(facing.y) < 0.3) {
        bool isSide = abs(facing.x) > abs(facing.z);
        float along = isSide ? q.z : q.x;
        float span = isSide ? width * 0.62 : width * 0.48;
        float2 pane = float2(abs(along) - span, q.y - wall * 0.52);
        float2 paneSize = float2(0.030, 0.040);
        bool isTower = index == 0 && q.y > wall * 1.25;
        if (isTower) pane = float2(along - (isSide ? width * 1.47 : 0.0), q.y - 0.31);
        float2 edge = abs(pane) - paneSize * (isTower ? 0.75 : 1.0);
        float glass = smoothstep(0.004, -0.004, max(edge.x, edge.y));
        float bars = smoothstep(0.002, 0.005, min(abs(pane.x), abs(pane.y)));
        float level = windowLevel(u, index * 2 + (along > 0.0 ? 1 : 0));
        if (isTower) level = max(windowLevel(u, 0), windowLevel(u, 1));
        albedo *= 1.0 - 0.8 * glass;
        emitted = mix(float3(1.0, 0.52, 0.16), float3(1.0, 0.78, 0.42), saturate(level)) *
          glass * (0.35 + 0.65 * bars) * (0.75 + 3.2 * level);
        emitted += float3(1.0, 0.5, 0.15) * exp(-length(max(edge, 0.0)) * 38.0) * (0.10 + 0.8 * level) * (1.0 - glass);
      }
    }

    float occlusion = mix(0.5, 1.0, saturate(village(p + n * 0.09).x / 0.09));
    float3 lit = float3(0.62, 0.78, 1.15) * saturate(dot(n, light)) * 0.85;
    lit += float3(0.13, 0.22, 0.44) * (0.6 + 0.4 * n.y);
    // The tree and the windows warm whatever is near them.
    float3 toTree = float3(0, groundY + 0.28, 0) - p;
    float treeDistance = length(toTree);
    lit += float3(1.0, 0.55, 0.22) * (0.5 + 0.5 * dot(n, toTree / treeDistance)) *
      exp(-treeDistance * 3.6) * (1.1 + 1.6 * u.glow);
    for (int i = 0; i < 4; i++) {
      float3 to = float3(buildings[i].x, groundY + 0.08, buildings[i].y) - p;
      float level = max(windowLevel(u, i * 2), windowLevel(u, i * 2 + 1));
      lit += float3(1.0, 0.50, 0.16) * exp(-dot(to, to) * 22.0) * (0.30 + 1.9 * level) * saturate(0.6 + 0.4 * n.y);
    }
    return albedo * lit * occlusion + emitted;
  }

  /// Flakes on nested cylinders around the globe's axis. Turning the cylinders whirls the snow, and
  /// each flake is a ball in space, so the rows never show.
  static float snowfall(float3 origin, float3 ray, float2 range, constant Uniforms &u) {
    float sum = 0.0;
    float a = max(dot(ray.xz, ray.xz), 1e-5);
    float b = dot(origin.xz, ray.xz) / a;
    float density = 0.34 + 0.66 * u.swirl;
    for (int shell = 0; shell < 8; shell++) {
      float radius = 0.10 + 0.112 * float(shell);
      float h = b * b - (dot(origin.xz, origin.xz) - radius * radius) / a;
      if (h < 0.0) continue;
      h = sqrt(h);
      float count = floor(6.28318 * radius / 0.105);
      float seed = hash(float2(float(shell) + 1.7, 4.1));
      float spin = u.spin * (1.35 - 0.8 * radius) + seed * 6.28318;
      float drop = u.fall * (0.7 + 0.6 * seed) + seed * 9.0;
      for (int side = -1; side <= 1; side += 2) {
        float t = -b + float(side) * h;
        if (t < range.x || t > range.y) continue;
        float3 p = origin + ray * t;
        float2 grid = float2((atan2(p.z, p.x) + spin) / 6.28318 * count, (p.y + drop) / 0.115);
        float2 cell = floor(grid);
        float2 id = float2(cell.x - count * floor(cell.x / count) + float(shell) * 31.0, fmod(cell.y, 512.0));
        float seedA = hash(id + 0.5);
        float seedB = hash(id.yx + 17.3);
        float size = 0.0125 * (0.5 + 0.95 * seedB * seedB) * smoothstep(seedA - 0.06, seedA + 0.06, density);
        if (size <= 0.0) continue;
        float2 center = cell + 0.5 + 0.27 * sin(float2(seedA, seedB) * 40.0 + u.time * (0.5 + seedB));
        float angle = center.x / count * 6.28318 - spin;
        float3 flake = float3(cos(angle) * radius, center.y * 0.115 - drop, sin(angle) * radius);
        float3 to = flake - origin;
        float away = length(to - ray * dot(to, ray));
        // Seen edge-on, a cylinder's cells are too narrow to hold a whole flake.
        float edgeOn = abs(dot(p.xz, ray.xz)) / radius;
        sum += smoothstep(0.25, 0.5, edgeOn) * smoothstep(size, size * 0.35, away) * (0.6 + 0.4 * seedB) * smoothstep(0.97, 0.88, length(flake));
      }
    }
    return sum;
  }

  /// The night behind the globe: out-of-focus lights over dark blue.
  static float3 night(float2 p, float time) {
    float3 color = mix(float3(0.020, 0.030, 0.075), float3(0.050, 0.075, 0.165), exp(-dot(p, p) * 0.32));
    for (int layer = 0; layer < 2; layer++) {
      float scale = layer == 0 ? 1.25 : 1.9;
      float2 grid = p * scale + float2(float(layer) * 3.7, 11.3);
      float2 cell = floor(grid);
      float seed = hash(cell + float(layer) * 9.0);
      float2 center = 0.5 + 0.22 * (float2(hash(cell + 3.1), hash(cell + 8.7)) - 0.5);
      float size = 0.13 + 0.17 * hash(cell + 5.5);
      float d = length(fract(grid) - center);
      float shape = smoothstep(size, size * 0.82, d) * (0.65 + 0.5 * smoothstep(size * 0.5, size, d));
      float3 tint = seed > 0.8 ? float3(0.95, 0.30, 0.20) : seed > 0.35 ? float3(1.0, 0.60, 0.24) : float3(0.30, 0.50, 0.95);
      // The titles above and below stay on a quiet background.
      float calm = smoothstep(1.75, 1.0, abs(p.y - 0.1));
      color += tint * shape * (seed > 0.42 || seed < 0.12 ? 0.13 : 0.0) * calm * (0.8 + 0.2 * sin(time * 0.6 + seed * 30.0));
    }
    return color;
  }

  /// Distance and what was hit: 0 wood, 1 brass.
  static float2 musicBox(float3 p, float keyAngle) {
    float wood = disc(p - float3(0, -1.01, 0), 0.86 - 0.10 * (p.y + 1.01), 0.23, 0.03);
    float2 hit = float2(wood * 0.95, 0.0);
    float brass = disc(p - float3(0, baseTop - 0.035, 0), 0.80, 0.055, 0.03);
    brass = min(brass, disc(p - float3(0, -1.27, 0), 0.95, 0.085, 0.035));
    // The winding key, on the front.
    float3 k = p - float3(0, -0.98, 0.86);
    brass = min(brass, disc(k.xzy, 0.085, 0.03, 0.012));
    brass = min(brass, disc(k.xzy - float3(0, 0.09, 0), 0.03, 0.09, 0.01));
    k.xy = rotate(k.xy, turned(keyAngle));
    k.z -= 0.17;
    float3 wing = float3(abs(k.x) - 0.125, k.y * 1.15, k.z);
    float loop = length(float2(length(wing.xy) - 0.088, wing.z)) - 0.026;
    brass = min(brass, min(loop * 0.85, box(k, float3(0.03, 0.05, 0.02)) - 0.01));
    return brass < hit.x ? float2(brass, 1.0) : hit;
  }

  static float3 musicBoxNormal(float3 p, float keyAngle) {
    float2 e = float2(0.0025, -0.0025);
    return normalize(e.xyy * musicBox(p + e.xyy, keyAngle).x + e.yyx * musicBox(p + e.yyx, keyAngle).x +
                     e.yxy * musicBox(p + e.yxy, keyAngle).x + e.xxx * musicBox(p + e.xxx, keyAngle).x);
  }

  /// What shiny things reflect: a cool window to the upper left, warm room light, dark below.
  static float3 room(float3 ray) {
    float3 color = mix(float3(0.05, 0.035, 0.03), float3(0.10, 0.14, 0.27), smoothstep(-0.3, 0.6, ray.y));
    color += float3(1.0, 0.62, 0.30) * 0.9 * pow(saturate(dot(ray, normalize(float3(0.75, 0.25, 0.6)))), 10.0);
    color += float3(0.75, 0.88, 1.1) * 1.6 * pow(saturate(dot(ray, normalize(float3(-0.6, 0.55, 0.6)))), 14.0);
    return color;
  }

  static float3 shadeMusicBox(float3 p, float3 ray, float material, constant Uniforms &u) {
    float3 n = musicBoxNormal(p, u.keyAngle);
    float3 mirrored = room(reflect(ray, n));
    float fresnel = pow(1.0 - saturate(-dot(n, ray)), 4.0);
    float underGlass = exp(-max(0.0, baseTop - p.y) * 6.0);
    float3 glow = float3(1.0, 0.60, 0.28) * underGlass * (0.16 + 0.30 * u.glow);
    if (material == 1.0) {
      float3 brass = float3(1.0, 0.70, 0.32);
      return brass * (mirrored * 1.25 + 0.10 + 0.22 * saturate(dot(n, moon)) + glow);
    }
    float angle = atan2(p.x, p.z);
    float grain = sin(p.y * 58.0 + 3.0 * sin(angle * 1.7 + 0.6) + 0.7 * sin(angle * 5.0 + p.y * 4.0));
    grain = 0.35 * grain + 0.25 * (hash(floor(float2(angle * 26.0, p.y * 230.0))) - 0.5);
    float3 wood = mix(float3(0.17, 0.058, 0.030), float3(0.31, 0.115, 0.052), 0.5 + grain);
    float3 lit = float3(0.55, 0.68, 0.95) * saturate(dot(n, moon)) + float3(1.0, 0.62, 0.34) * (0.45 + 0.5 * saturate(n.x)) + glow;
    return wood * lit + mirrored * (0.05 + 0.5 * fresnel);
  }

  static float3 table(float3 p, constant Uniforms &u) {
    float radius = length(p.xz);
    float3 wood = float3(0.055, 0.032, 0.030) * (0.85 + 0.15 * sin(p.z * 26.0 + 2.0 * sin(p.x * 2.0)));
    float3 color = wood * (0.55 + 1.1 * exp(-radius * 0.8));
    color += float3(1.0, 0.52, 0.22) * exp(-max(0.0, radius - 0.9) * 2.4) * (0.050 + 0.07 * u.glow);
    return color * smoothstep(0.88, 1.25, radius);
  }

  /// Everything seen through the glass, along a ray that is already bent by it.
  static float3 inside(float3 origin, float3 ray, constant Uniforms &u) {
    float end = hitSphere(origin, ray, 0.985).y;
    float2 turn = turned(u.turn);
    float3 villageOrigin = origin;
    float3 villageRay = ray;
    float3 light = normalize(moon);
    villageOrigin.xz = rotate(origin.xz, turn);
    villageRay.xz = rotate(ray.xz, turn);
    light.xz = rotate(light.xz, turn);

    float t = 0.0;
    float2 hit = float2(1.0, -1.0);
    for (int step = 0; step < 56 && t < end; step++) {
      hit = village(villageOrigin + villageRay * t);
      if (hit.x < 0.0016 + 0.0008 * t) break;
      t += hit.x;
    }

    float3 far = origin + ray * end;
    float3 color = mix(float3(0.10, 0.19, 0.42), float3(0.030, 0.060, 0.190), smoothstep(-0.4, 0.9, far.y));
    color += float3(0.45, 0.30, 0.26) * exp(-abs(far.y + 0.35) * 3.5) * 0.5;
    // The last step may stop just short of the surface at a grazing angle.
    if (t < end && hit.x < 0.006) {
      float3 surface = shadeVillage(villageOrigin + villageRay * t, villageRay, hit.y, light, u);
      color = mix(surface, color, saturate(t * 0.10));
    } else {
      t = end;
    }

    // Light hangs in the snowy air around the star and the ringing windows.
    float3 to = starPosition - villageOrigin;
    float along = clamp(dot(to, villageRay), 0.0, t);
    float away = length(to - villageRay * along);
    color += float3(1.0, 0.72, 0.36) * (exp(-away * 13.0) * 0.85 + exp(-away * 4.0) * 0.12) * (1.0 + 0.9 * u.glow);
    for (int i = 0; i < 4; i++) {
      float level = max(windowLevel(u, i * 2), windowLevel(u, i * 2 + 1));
      to = float3(buildings[i].x, groundY + 0.10, buildings[i].y) - villageOrigin;
      along = clamp(dot(to, villageRay), 0.0, t + 0.12);
      away = length(to - villageRay * along);
      color += float3(1.0, 0.55, 0.20) * exp(-away * 7.5) * level * 0.65;
    }

    // A shake lifts a white cloud from the ground.
    float haze = u.swirl * u.swirl * (0.06 + 0.30 * smoothstep(0.7, -0.5, origin.y + ray.y * t * 0.5));
    color = mix(color, float3(0.52, 0.64, 0.88), haze * saturate(t * 0.9));
    color += float3(0.86, 0.93, 1.0) * min(snowfall(origin, ray, float2(0.0, t), u), 1.4) * 0.92;
    return color;
  }

  fragment float4 snowGlobeFragment(float4 position [[position]], constant Uniforms &u [[buffer(0)]]) {
    // Wide screens fit the globe's height instead of its width.
    float2 p = (position.xy - 0.5 * u.size) / min(u.size.x * 0.5, u.size.y * 0.27);
    p.y = -p.y;

    float2 yaw = turned(u.tilt.x);
    float2 pitch = turned(0.17 + u.tilt.y);
    float3 origin = float3(0, 0, 6.6);
    float3 ray = normalize(float3(p.x * 1.17, p.y * 1.17 - 0.12, -6.6));
    origin.yz = rotate(origin.yz, float2(pitch.x, -pitch.y));
    ray.yz = rotate(ray.yz, float2(pitch.x, -pitch.y));
    origin.xz = rotate(origin.xz, yaw);
    ray.xz = rotate(ray.xz, yaw);

    float3 color = night(p + 0.6 * u.tilt, u.time);
    float depth = 1e3;
    if (ray.y < 0.0) {
      depth = (tableY - origin.y) / ray.y;
      float3 surface = origin + ray * depth;
      color = mix(color, table(surface, u), smoothstep(-6.5, -1.5, surface.z));
    }

    float2 bounds = hitSphere(origin - float3(0, -1.03, 0.1), ray, 1.12);
    if (bounds.x < bounds.y) {
      float t = bounds.x;
      for (int step = 0; step < 48 && t < bounds.y; step++) {
        float2 hit = musicBox(origin + ray * t, u.keyAngle);
        if (hit.x < 0.002) {
          depth = t;
          color = shadeMusicBox(origin + ray * t, ray, hit.y, u);
          break;
        }
        t += hit.x;
      }
    }

    float2 glass = hitSphere(origin, ray, 1.0);
    if (glass.x < glass.y && glass.x < depth) {
      float3 surface = origin + ray * glass.x;
      float3 n = surface;
      float facing = saturate(-dot(n, ray));
      float fresnel = pow(1.0 - facing, 3.2);
      // Real water would turn the village upside down near the rim. This bends just enough.
      float3 bent = refract(ray, n, 0.86);
      // Below its rim the globe sits in the base.
      if (surface.y > baseTop) {
        color = inside(surface * 0.985, bent, u);
        color *= 1.0 - 0.45 * fresnel;
      }
      float3 mirrored = reflect(ray, n);
      color += room(mirrored) * (0.05 + 0.75 * fresnel);
      // The window's reflection, with its cross.
      float2 pane = float2(dot(mirrored, normalize(float3(0.75, 0.0, 0.66))), mirrored.y) - float2(-0.42, 0.66);
      float2 edge = abs(pane) - float2(0.17, 0.15);
      float shine = smoothstep(0.03, -0.03, max(edge.x, edge.y)) * smoothstep(0.008, 0.024, min(abs(pane.x), abs(pane.y)));
      color += float3(0.75, 0.88, 1.0) * shine * smoothstep(0.15, 0.5, facing) * 0.34;
      color += float3(1.0, 0.70, 0.42) * pow(saturate(dot(mirrored, normalize(float3(0.62, -0.42, 0.66)))), 60.0) * 0.35;
      color += float3(0.55, 0.72, 1.0) * pow(1.0 - facing, 7.0) * 0.55;
    }

    color = 1.0 - exp(-color * 1.45);
    color = pow(color, 0.92);
    color *= 1.0 - 0.10 * dot(p, p) * 0.35;
    // Dithers away the banding that dark gradients show in compressed video.
    color += (hash(position.xy + fract(u.time) * 61.0) - 0.5) * 0.016;
    return float4(color, 1.0);
  }
  """
