/// The village's geometry, and the kernels that compute it once into 3D textures: its shape as
/// distances, and how much light reaches every point from the sky, the big tree and the windows.
/// Marching the textures costs the same however detailed the village is.
///
/// One unit is the globe's radius, and the globe's centre is the origin.
let villageShaderSource = """
  #include <metal_stdlib>
  using namespace metal;

  constant float groundY = -0.46;
  constant float treeHeight = 0.90;
  constant float3 starPosition = float3(0.0, 0.475, 0.0);
  /// The village: x, z, half width, wall height. The first one is the church, whose bell
  /// `church` in village.ts places too.
  constant float4 buildings[4] = {
    float4(0.05, 0.50, 0.085, 0.20), float4(0.52, -0.06, 0.13, 0.17),
    float4(-0.04, -0.54, 0.12, 0.20), float4(-0.52, 0.06, 0.12, 0.16),
  };
  constant float2 buildingTurns[4] = {
    float2(0.995, 0.10), float2(0.88, 0.475), float2(0.98, -0.199), float2(0.90, -0.436),
  };
  /// Small firs: x, z, height.
  constant float3 pines[4] = {
    float3(0.37, 0.40, 0.30), float3(-0.34, 0.42, 0.24),
    float3(-0.40, -0.38, 0.33), float3(0.38, -0.42, 0.28),
  };

  /// The middle of the church's belfry, from the ground.
  constant float belfryY = 0.325;

  /// What a point belongs to.
  constant float snowId = 0.0;
  constant float treeId = 1.0;
  constant float pineId = 2.0;
  constant float starId = 3.0;
  /// 4–7: the walls of a building.
  constant float wallId = 4.0;
  constant float carollerId = 8.0;
  constant float trimId = 9.0;
  constant float brickId = 10.0;
  constant float baubleId = 11.0;
  /// The church's snow.
  constant float loadId = 12.0;

  /// The box the textures cover. The star and the carollers are too fine for them.
  constant float3 volumeMin = float3(-1.0, -0.62, -1.0);
  constant float3 volumeSize = float3(2.0, 1.16, 2.0);
  constexpr sampler volumeSampler(filter::linear, address::clamp_to_edge);

  static float hash(float2 p) {
    p = fract(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
  }

  static float hash(float3 p) {
    p = fract(p * float3(0.1031, 0.1130, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
  }

  static float noise(float3 p) {
    float3 cell = floor(p);
    float3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float2 e = float2(0.0, 1.0);
    return mix(mix(mix(hash(cell), hash(cell + e.yxx), f.x), mix(hash(cell + e.xyx), hash(cell + e.yyx), f.x), f.y),
               mix(mix(hash(cell + e.xxy), hash(cell + e.yxy), f.x), mix(hash(cell + e.xyy), hash(cell + e.yyy), f.x), f.y), f.z);
  }

  static float fbm(float3 p) {
    return 0.55 * noise(p) + 0.29 * noise(p * 2.03 + 7.1) + 0.16 * noise(p * 4.1 + 3.7);
  }

  static float2 rotate(float2 p, float2 cosSin) {
    return float2(p.x * cosSin.x - p.y * cosSin.y, p.x * cosSin.y + p.y * cosSin.x);
  }

  static float2 turned(float angle) { return float2(cos(angle), sin(angle)); }

  static float smoothMin(float a, float b, float k) {
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
  }

  static float box(float3 p, float3 size) {
    float3 q = abs(p) - size;
    return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
  }

  static float box(float2 p, float2 size) {
    float2 q = abs(p) - size;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
  }

  static float3 toBuilding(float3 p, int index) {
    float4 b = buildings[index];
    p -= float3(b.x, groundY, b.y);
    p.xz = rotate(p.xz, buildingTurns[index]);
    return p;
  }

  static float buildingDepth(int index) { return buildings[index].z * (index == 0 ? 1.55 : 1.2); }

  static float ground(float3 p) {
    float radius = length(p.xz);
    float height = groundY - 0.05 * radius * radius;
    height += 0.012 * sin(p.x * 5.0 + 1.0) * cos(p.z * 4.3) + 0.030 * (fbm(float3(p.xz * 5.0, 2.0)) - 0.5);
    // Snow piles up against the walls, and a trodden path runs around the village.
    for (int i = 0; i < 4; i++) {
      float3 q = toBuilding(p, i);
      height += 0.032 * exp(-max(box(q.xz, float2(buildings[i].z, buildingDepth(i))), 0.0) * 30.0);
    }
    float path = smoothstep(0.055, 0.015, abs(radius - 0.735 - 0.02 * sin(atan2(p.z, p.x) * 5.0)));
    height -= path * (0.010 + 0.012 * noise(float3(p.xz * 38.0, 9.0)));
    return (p.y - height) * 0.85;
  }

  /// How far a fir's branches reach at a height of 0–1.
  static float firRadius(float up, float height) { return height * 0.41 * pow(saturate(1.0 - up), 0.85); }

  static float fir(float3 p, float height, float layers, float seed) {
    float radius = length(p.xz);
    float up = p.y / height;
    float bound = max(radius * 0.92 - height * 0.47 * (1.12 - up) * 0.92, max(p.y - height * 1.05, -p.y - 0.05));
    if (bound > 0.05) return bound;

    float spacing = height / layers;
    // Branches hang: further out, the same branch is lower.
    float level = (p.y + 0.34 * radius) / spacing;
    float layer = floor(level);
    float layerUp = (layer + 0.5) / layers;
    float layerSeed = hash(float2(layer + 3.0, seed));
    float reach = firRadius(layerUp, height) * (0.92 + 0.2 * layerSeed);
    float count = floor(7.0 + (layers > 10.0 ? 15.0 : 8.0) * saturate(1.0 - layerUp));
    float around = (atan2(p.z, p.x) / 6.28318 + 0.5 + layerSeed) * count;
    float branch = floor(around);
    branch -= count * floor(branch / count);
    float branchSeed = hash(float2(branch + 1.0, layer * 3.1 + seed));
    float len = reach * (0.80 + 0.30 * branchSeed);
    float along = saturate(radius / max(len, 0.001));
    float across = (fract(around) - 0.5) / count * 6.28318 * radius;
    float3 q = float3(abs(across) - len * 0.27 * (1.12 - along),
                      abs(fract(level) - 0.5 + 0.12 * (branchSeed - 0.5)) * spacing - spacing * 0.34 * (1.12 - 0.7 * along),
                      radius - len);
    float d = length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
    d = layerUp < 1.0 ? d : 1.0;
    // The dense middle, so that no light shows through, and the tip.
    d = min(d, max(radius - firRadius(up, height) * 0.62, max(p.y - height * 0.97, -p.y - 0.05)));
    d = min(d, max(radius - height * 0.012 * (1.6 - up), abs(p.y - height * 0.5) - height * 0.5));
    // Twigs.
    float fine = 1.0 / max(spacing, 0.03);
    d -= spacing * 0.15 * (noise(p * fine * 6.5) - 0.45) + spacing * 0.10 * (noise(p * fine * 17.0) - 0.5);
    return d * 0.6;
  }

  /// The bauble nearest to a point.
  static float3 baubleCenter(float3 p) {
    p.y -= groundY;
    float row = clamp(floor(p.y / 0.092), 1.0, 7.0);
    float y = (row + 0.45) * 0.092;
    float up = y / treeHeight;
    float reach = firRadius(up, treeHeight) * 0.90;
    float count = floor(3.0 + reach * 26.0);
    float around = (atan2(p.z, p.x) / 6.28318 + 0.5) * count + 0.37 * row;
    float angle = ((floor(around) + 0.5 - 0.37 * row) / count - 0.5) * 6.28318;
    return float3(cos(angle) * reach, groundY + y - 0.02, sin(angle) * reach);
  }

  /// The slope of a building's roof: sine and cosine.
  static float2 roofSlope(int index) { return index == 0 ? float2(0.80, 0.60) : float2(0.66, 0.7512656); }

  static float ridgeHeight(int index) {
    float2 slope = roofSlope(index);
    return buildings[index].w + buildings[index].z * 1.2 * slope.x / slope.y;
  }

  /// The length of a roof's side, from the ridge to the eaves.
  static float roofLength(int index) { return buildings[index].z * 1.24 / roofSlope(index).y; }

  /// A place on a roof: along it from the ridge down, and out of it.
  static float2 onRoof(float3 p, int index) {
    float2 slope = roofSlope(index);
    float2 v = float2(abs(p.x), p.y - ridgeHeight(index));
    return float2(dot(v, float2(slope.y, -slope.x)), dot(v, slope));
  }

  /// A part of the snow on a roof, in the building's coordinates: how much of it there is, 0–1, how
  /// far it has slid, and from where to where it lay.
  static float roofSnow(float3 p, int index, float amount, float slide, float from, float to) {
    float2 q = onRoof(p, index);
    float end = min(to + slide, roofLength(index) * 0.98);
    float reach = (end - from - slide) * 0.5 - 0.012;
    if (amount < 0.02 || reach <= 0.0) return 1.0;
    float3 grain = float3(q.x - slide, p.x > 0.0 ? 3.0 : 9.0, p.z);
    float lumps = 0.012 * (fbm(grain * 22.0 + float(index) * 5.0) - 0.5);
    // Fresh snow is thin and starts in patches.
    if (amount < 1.0) lumps -= 0.022 * (1.0 - amount) * (fbm(grain * 34.0 + 2.0) - 0.36);
    float d = box(float3(q.x - (from + slide + end) * 0.5, q.y - 0.012 - 0.018 * amount, p.z),
                  float3(reach, 0.004 * amount, buildingDepth(index) * 1.12 - 0.012));
    return (d - 0.014 * amount - lumps * mix(0.6, 1.0, amount)) * 0.8;
  }

  /// Distance and what it belongs to.
  static float2 building(float3 p, int index) {
    float width = buildings[index].z;
    float wall = buildings[index].w;
    float depth = buildingDepth(index);
    float bound = box(p - float3(0, 0.22, 0.03), float3(width * 1.35, 0.40, depth * 1.45));
    if (bound > 0.06) return float2(bound, trimId);

    float steep = index == 0 ? 0.80 : 0.66;
    float flat = sqrt(1.0 - steep * steep);
    float ridge = wall + width * 1.2 * steep / flat;
    float slope = (abs(p.x) * steep + (p.y - ridge) * flat);
    float body = max(box(p - float3(0, ridge * 0.5 - 0.03, 0), float3(width, ridge * 0.5 + 0.03, depth)), slope);
    float2 hit = float2(body, wallId + float(index));

    // Along the roof from the ridge down, and out of it.
    float2 v = float2(abs(p.x), p.y - ridge);
    float2 q = float2(dot(v, float2(flat, -steep)), dot(v, float2(steep, flat)));
    float len = width * 1.24 / flat;
    float boards = box(float3(q.x - len * 0.5, q.y - 0.007, p.z), float3(len * 0.5, 0.007, depth * 1.14));
    if (boards < hit.x) hit = float2(boards, trimId);
    // The church's own snow comes and goes, so it is drawn apart from the textures.
    if (index != 0) {
      float cover = roofSnow(p, index, 1.0, 0.0, 0.0, 1.0);
      if (cover < hit.x) hit = float2(cover, snowId);
    }

    if (index == 0) {
      float3 t = p - float3(0, 0, depth * 0.95);
      // The roof ends at the tower: it must not reach into the belfry.
      hit.x = max(hit.x, -box(t - float3(0, belfryY - 0.005, 0), float3(0.049, 0.061, 0.049)));
      float tower = box(t - float3(0, 0.16, 0), float3(0.050, 0.22, 0.050));
      // The belfry is open on all sides: the bell is drawn on its own.
      float3 arch = float3(abs(t.x), t.y - belfryY + 0.015, abs(t.z));
      tower = max(tower, -min(box(arch.xy, float2(0.034, 0.051)), box(arch.zy, float2(0.034, 0.051))));
      if (tower < hit.x) hit = float2(tower, wallId);
      float ledge = box(t - float3(0, 0.378, 0), float3(0.060, 0.006, 0.060));
      if (ledge < hit.x) hit = float2(ledge, trimId);
      float across = max(max(abs(t.x), abs(t.z)), (abs(t.x) + abs(t.z)) * 0.72);
      float spire = max(dot(float2(across, t.y - 0.384), float2(0.945, 0.326)) - 0.055, 0.384 - t.y);
      spire -= 0.004 * (fbm(p * 40.0) - 0.4);
      if (spire < hit.x) hit = float2(spire * 0.9, snowId);
      float knob = min(length(t - float3(0, 0.560, 0)) - 0.007, box(t - float3(0, 0.572, 0), float3(0.0025, 0.022, 0.0025)));
      if (knob < hit.x) hit = float2(knob, trimId);
    } else {
      float3 t = p - float3(width * 0.5, wall + width * 0.72, -depth * 0.4);
      float chimney = box(t, float3(0.021, 0.075, 0.021));
      if (chimney < hit.x) hit = float2(chimney, brickId);
      float cap = box(t - float3(0, 0.080, 0), float3(0.019, 0.002, 0.019)) - 0.009;
      if (cap < hit.x) hit = float2(cap, snowId);
    }
    return hit;
  }

  static float2 villageMap(float3 p) {
    float2 hit = float2(ground(p), snowId);
    float tree = fir(p - float3(0, groundY, 0), treeHeight, 14.0, 1.0);
    if (tree < hit.x) hit = float2(tree, treeId);
    float balls = (length(p - baubleCenter(p)) - 0.0145) * 0.8;
    if (balls < hit.x) hit = float2(balls, baubleId);
    for (int i = 0; i < 4; i++) {
      float d = fir(p - float3(pines[i].x, groundY - 0.03, pines[i].y), pines[i].z, 7.0, float(i) + 5.0);
      if (d < hit.x) hit = float2(d, pineId);
      float2 house = building(toBuilding(p, i), i);
      // Drifts soften where the walls meet the ground.
      if (house.x < hit.x) hit = house;
    }
    return hit;
  }

  static float3 toVolume(float3 p) { return (p - volumeMin) / volumeSize; }

  static float shapeAt(texture3d<float> shape, float3 p) { return shape.sample(volumeSampler, toVolume(p)).x; }

  kernel void bakeShape(texture3d<float, access::write> shape [[texture(0)]], uint3 id [[thread_position_in_grid]]) {
    float3 size = float3(shape.get_width(), shape.get_height(), shape.get_depth());
    float3 p = volumeMin + (float3(id) + 0.5) / size * volumeSize;
    shape.write(float4(villageMap(p).x), id);
  }

  /// How much of a light of some size is seen from a point.
  static float seen(texture3d<float> shape, float3 p, float3 direction, float distance, float softness) {
    float open = 1.0;
    float t = 0.012;
    for (int step = 0; step < 18 && t < distance; step++) {
      float d = shapeAt(shape, p + direction * t);
      open = min(open, 0.5 + 0.5 * d * softness / t);
      if (open <= 0.0) return 0.0;
      // Further away the shadow is softer, and needs no such small steps.
      t += max(abs(d), 0.012 + 0.06 * t);
    }
    return smoothstep(0.0, 1.0, open);
  }

  kernel void bakeLight(texture3d<float> shape [[texture(0)]],
                        texture3d<float, access::write> ambient [[texture(1)]],
                        texture3d<float, access::write> windows [[texture(2)]],
                        uint3 id [[thread_position_in_grid]]) {
    float3 size = float3(ambient.get_width(), ambient.get_height(), ambient.get_depth());
    float3 p = volumeMin + (float3(id) + 0.5) / size * volumeSize;
    // Points under a surface are lit like the surface, so that no darkness leaks out of it.
    float depth = shapeAt(shape, p);
    if (depth < 0.012) {
      float2 e = float2(0.012, -0.012);
      float3 out = e.xyy * shapeAt(shape, p + e.xyy) + e.yyx * shapeAt(shape, p + e.yyx) +
        e.yxy * shapeAt(shape, p + e.yxy) + e.xxx * shapeAt(shape, p + e.xxx);
      p += normalize(out + float3(0, 1e-6, 0)) * min(0.05, 0.016 - depth);
    }

    float sky = 0.0;
    for (int i = 0; i < 22; i++) {
      float y = (float(i) + 0.5) / 22.0;
      float angle = float(i) * 2.39996;
      float flat = sqrt(1.0 - y * y);
      sky += seen(shape, p, float3(cos(angle) * flat, y, sin(angle) * flat), 0.45, 3.0);
    }

    float tree = 0.0;
    for (int i = 0; i < 20; i++) {
      float up = 0.06 + 0.86 * (float(i) + 0.5) / 20.0;
      float reach = firRadius(up, treeHeight) + 0.03;
      float angle = float(i) * 2.39996;
      float3 to = float3(cos(angle) * reach, groundY + up * treeHeight, sin(angle) * reach) - p;
      float distance = length(to);
      tree += seen(shape, p, to / distance, distance - 0.03, 5.0) / (distance * distance + 0.012);
    }

    float4 house = 0.0;
    for (int i = 0; i < 4; i++) {
      float2 reach = float2(buildings[i].z, buildingDepth(i)) + 0.012;
      float3 q = toBuilding(p, i);
      float2 back = float2(buildingTurns[i].x, -buildingTurns[i].y);
      for (int side = 0; side < 4; side++) {
        float2 facing = side == 0 ? float2(1, 0) : side == 1 ? float2(-1, 0) : side == 2 ? float2(0, 1) : float2(0, -1);
        float3 to = float3(facing.x * reach.x, buildings[i].w * 0.52, facing.y * reach.y) - q;
        float distance = length(to);
        float front = saturate(-dot(to.xz, facing) / distance);
        if (front <= 0.0) continue;
        to.xz = rotate(to.xz, back);
        house[i] += front * seen(shape, p, to / distance, distance - 0.02, 4.0) / (distance * distance + 0.010);
      }
    }
    ambient.write(float4(sky / 22.0, tree / 20.0, 0, 0), id);
    windows.write(house, id);
  }
  """
