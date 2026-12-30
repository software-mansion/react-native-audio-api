/// Compiled at runtime, so the module needs no Metal library resource.
///
/// The glass, the table and the snow are intersected analytically, the base is marched, and the
/// village is marched through the textures `VillageVolume` has computed.
let snowGlobeShaderSource = villageShaderSource + roomShaderSource + """

  constant float baseTop = -0.57;
  constant float tableY = -1.36;
  constant float insideHeight = -0.30;
  constant float3 moon = float3(-0.55, 0.62, 0.56);
  /// The bell's place in the village.
  constant float3 belfryPlace = float3(0.0625, groundY + belfryY + 0.005, 0.6247);
  constant float3 navePlace = float3(0.05, groundY + 0.26, 0.50);
  constant float3 warmLight = float3(1.0, 0.56, 0.22);

  /// The carollers: x, z, height. `singers` in village.ts has the same places, for their voices.
  constant float3 carollers[3] = {
    float3(0.525, 0.235, 0.100), float3(0.575, 0.185, 0.084), float3(0.600, 0.255, 0.092),
  };
  constant float3 carollersPlace = float3(0.565, groundY + 0.03, 0.225);
  /// The parts of a caroller.
  constant float coatId = 20.0;
  constant float skinId = 21.0;
  constant float woolId = 22.0;
  constant float bookId = 23.0;
  constant float bellId = 24.0;

  struct Firework {
    float3 place;
    float3 color;
    /// How far its stars fly.
    float reach;
    /// Seconds since it burst: before that it still climbs.
    float age;
    float seed;
    /// Golden, with long tails that sink slowly.
    float isWillow;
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
    float inside;
    float4 windows[2];
    float orbit;
    /// How far the red house's door is open, 0–1.
    float door;
    /// The angle of the bell.
    float bell;
    /// How loud the carollers sing.
    float singing;
    /// Seconds since each of the last notes of the melody.
    float4 notes;
    /// Inside, the camera: its place, and how far up it looks.
    float4 eye;
    /// Which way it faces.
    float2 gaze;
    /// Seconds since the church's roof was shaken.
    float dust;
    /// Whether the camera is in the red house.
    float indoors;
    /// How far the snow goes on beyond the glass, 0–1: inside, there is no edge to see.
    float vista;
    /// How much snow lies on the church, 0–1.
    float load;
    /// Whether it is coming down.
    float isSliding;
    /// The pieces it breaks into: when each lets go and how fast it gets, on the left side of the
    /// roof and on the right. Three rows from the eaves up, of five from the back to the front.
    float4 pieces[15];
    /// The light of the fireworks on everything, and where it comes from.
    float4 flash;
    float4 flashFrom;
    Firework fireworks[12];
  };

  struct Village {
    texture3d<float> shape [[texture(0)]];
    texture3d<float> ambient [[texture(1)]];
    texture3d<float> windows [[texture(2)]];
    texture3d<float> room [[texture(3)]];
    texture3d<float> roomLight [[texture(4)]];
  };

  vertex float4 snowGlobeVertex(uint id [[vertex_id]]) {
    float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
  }

  /// Entry and exit distances, or entry > exit for a miss.
  static float2 hitSphere(float3 origin, float3 ray, float radius) {
    float b = dot(origin, ray);
    float h = b * b - dot(origin, origin) + radius * radius;
    if (h < 0.0) return float2(1.0, -1.0);
    h = sqrt(h);
    return float2(-b - h, -b + h);
  }

  static float disc(float3 p, float radius, float halfHeight, float round) {
    float2 q = float2(length(p.xz) - radius, abs(p.y) - halfHeight) + round;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - round;
  }

  static float capsule(float3 p, float3 a, float3 b, float radius) {
    float3 pa = p - a;
    float3 ba = b - a;
    return length(pa - ba * saturate(dot(pa, ba) / dot(ba, ba))) - radius;
  }

  static float fresnel(float cosine, float base) { return base + (1.0 - base) * pow(1.0 - saturate(cosine), 5.0); }

  // MARK: The village

  /// A caroller of height 1 at the origin, facing +z.
  static float2 carollerShape(float3 p) {
    float radius = length(p.xz);
    float coat = max((radius - mix(0.27, 0.12, saturate(p.y / 0.68))) * 0.92, max(p.y - 0.70, -p.y));
    float side = p.x < 0.0 ? -1.0 : 1.0;
    float arm = capsule(p, float3(side * 0.14, 0.60, 0.0), float3(side * 0.075, 0.47, 0.19), 0.046);
    float2 hit = float2(smoothMin(coat, arm, 0.03), coatId);
    float head = min(length(p - float3(0, 0.82, 0)) - 0.105, length(p - float3(0, 0.805, 0.108)) - 0.017);
    head = min(head, length(p - float3(side * 0.07, 0.47, 0.215)) - 0.036);
    if (head < hit.x) hit = float2(head, skinId);
    float scarf = length(float2(radius - 0.095, p.y - 0.70)) - 0.036;
    float hat = max(length(p - float3(0, 0.865, -0.01)) - 0.118, 0.865 - p.y);
    hat = min(hat, length(float2(radius - 0.106, p.y - 0.872)) - 0.024);
    hat = min(hat, length(p - float3(0, 1.0, -0.01)) - 0.040);
    float wool = min(scarf, hat);
    if (wool < hit.x) hit = float2(wool, woolId);
    float3 q = p - float3(0, 0.51, 0.225);
    q.yz = rotate(q.yz, float2(0.80, -0.60));
    q.y -= 0.12 * abs(q.x);
    float book = box(q, float3(0.10, 0.010, 0.068));
    if (book < hit.x) hit = float2(book, bookId);
    return hit;
  }

  /// Singing, they sway and stretch.
  static float3 toCaroller(float3 p, int index, constant Uniforms &u) {
    float3 place = carollers[index];
    float2 out = normalize(place.xy);
    p -= float3(place.x, groundY - 0.028, place.y);
    p = float3(p.x * out.y - p.z * out.x, p.y, p.x * out.x + p.z * out.y) / place.z;
    p.x -= p.y * 0.075 * sin(u.time * 2.3 + float(index) * 1.3) * saturate(0.35 + u.singing);
    p.y /= 1.0 + 0.035 * u.singing;
    return p;
  }

  static float2 carollerGroup(float3 p, constant Uniforms &u) {
    float2 hit = float2(1.0, coatId);
    for (int i = 0; i < 3; i++) {
      float2 one = carollerShape(toCaroller(p, i, u)) * float2(carollers[i].z, 1.0);
      if (one.x < hit.x) hit = one;
    }
    return hit;
  }

  static float star(float2 p, float radius) {
    float2 k1 = float2(0.809016994, -0.587785252);
    float2 k2 = float2(-k1.x, k1.y);
    p.x = abs(p.x);
    p -= 2.0 * max(dot(k1, p), 0.0) * k1;
    p -= 2.0 * max(dot(k2, p), 0.0) * k2;
    p.x = abs(p.x);
    p.y -= radius;
    float2 ba = 0.42 * float2(-k1.y, k1.x) - float2(0, 1);
    float h = clamp(dot(p, ba) / dot(ba, ba), 0.0, radius);
    return length(p - ba * h) * sign(p.y * ba.x - p.x * ba.y);
  }

  static float starShape(float3 p) {
    p -= starPosition;
    float a = star(p.xy, 0.052);
    float b = star(p.zy, 0.052);
    return min(max(a, abs(p.z) + a * 0.55), max(b, abs(p.x) + b * 0.55)) * 0.7;
  }

  /// The church's bell, hanging in the belfry.
  static float bellShape(float3 p, constant Uniforms &u) {
    p = toBuilding(p, 0) - float3(0, belfryY + 0.032, buildingDepth(0) * 0.95);
    p.xy = rotate(p.xy, turned(u.bell));
    float up = saturate((p.y + 0.050) / 0.042);
    float radius = 0.0085 + 0.0060 * (1.0 - up) + 0.0085 * pow(1.0 - up, 5.0);
    float shell = max((length(p.xz) - radius) * 0.8, max(p.y + 0.008, -p.y - 0.050));
    float clapper = length(p - float3(0, -0.051, 0)) - 0.0040;
    float yoke = box(p - float3(0, -0.003, 0), float3(0.014, 0.0035, 0.004));
    return min(min(shell, clapper), yoke);
  }

  /// When a piece lets go and how fast it gets. The side is -1 or 1.
  static float2 piece(int row, int column, float side, constant Uniforms &u) {
    float4 both = u.pieces[clamp(row, 0, 2) * 5 + clamp(column, 0, 4)];
    return side < 0.0 ? both.xy : both.zw;
  }

  /// A piece creeps, sticks, and then slides faster and faster.
  static float slideOf(float2 piece, float time) {
    float since = time - piece.x;
    float run = max(since - 0.55, 0.0);
    return 0.010 * smoothstep(0.0, 0.45, since) + piece.y * run * run;
  }

  static float churchSnow(float3 p, constant Uniforms &u) {
    p = toBuilding(p, 0);
    float d = 1.0;
    float reach = buildingDepth(0) * 1.12;
    float len = roofLength(0);
    float2 q = onRoof(p, 0);
    // It is a thin sheet on the roof: above, below and past its ends there is no need to know its shape.
    float beyond = max(max(q.y - 0.058, 0.004 - q.y), max(abs(p.z) - reach, q.x - len) - 0.006);
    if (beyond > 0.016) return beyond * 0.75;
    if (u.isSliding > 0.5) {
      float side = p.x < 0.0 ? -1.0 : 1.0;
      float wander = noise(float3(q.x * 24.0, p.z * 21.0, side * 4.0));
      for (int row = 0; row < 3; row++) {
        // The cracks between the pieces wander, and those of two rows don't meet.
        float along = (p.z + reach) / (2.0 * reach) * 5.0 + 0.8 * (wander - 0.5) * (row == 1 ? -1.0 : 1.0) + 0.3 * float(row - 1);
        int column = clamp(int(floor(along)), 0, 4);
        float2 one = piece(row, column, side, u);
        float slide = slideOf(one, u.dust);
        float moved = smoothstep(0.0, 0.010, slide);
        // Clearly out of this row's reach, whatever its edges look like.
        float apart = max(len * (1.0 - float(row + 1) / 3.0) + slide - q.x, q.x - len * (1.0 - float(row) / 3.0) - slide) - (row == 0 ? 0.1 : 0.025);
        if (apart > 0.05) {
          d = min(d, apart - 0.02);
          continue;
        }
        // Its upper and lower edges are ragged. While it lies still it holds on to its neighbours.
        float lower = len * (1.0 - float(row) / 3.0) + (row == 0 ? 0.1 : 0.050 * (noise(float3(p.z * 38.0, float(row) * 5.0, side * 3.0)) - 0.5));
        float upper = row == 2 ? 0.0 : len * (1.0 - float(row + 1) / 3.0) + 0.050 * (noise(float3(p.z * 38.0, float(row + 1) * 5.0, side * 3.0)) - 0.5);
        // Out of this row's reach.
        float beside = max(upper + slide - q.x, q.x - lower - slide);
        if (beside > 0.05) {
          d = min(d, beside - 0.02);
          continue;
        }
        float hold = 0.022 * (1.0 - moved);
        float part = roofSnow(p, 0, u.load, slide, max(upper - hold, 0.0), lower + hold);
        float edge = min(fract(along), 1.0 - fract(along)) * reach * 0.4;
        if (along > 0.1 && along < 4.9) part = max(part, (0.0045 * moved - edge) * 0.6);
        d = min(d, part);
      }
      d *= 0.75;
    } else {
      d = roofSnow(p, 0, u.load, 0.0, 0.0, 1.0);
    }
    // Not inside the tower.
    return max(d, -box(p - float3(0, 0.19, buildingDepth(0) * 0.95), float3(0.052, 0.20, 0.052)));
  }

  /// What a ray can hit. The id is only known for what isn't in the textures. `passes` tells which of
  /// the fine things the ray comes near: the carollers, the star, the church's snow and the bell.
  static float2 scene(float3 p, bool4 passes, Village village, constant Uniforms &u) {
    float2 hit = float2(shapeAt(village.shape, p), -1.0);
    if (passes.x) {
      float group = length(p - carollersPlace) - 0.125;
      hit = nearer(hit, group > 0.02 ? float2(group, -1.0) : carollerGroup(p, u));
    }
    if (passes.y) {
      float top = length(p - starPosition) - 0.055;
      hit = nearer(hit, top > 0.02 ? float2(top, -1.0) : float2(starShape(p), starId));
    }
    if (passes.z) {
      float nave = box(p - navePlace, float3(0.15, 0.12, 0.19));
      hit = nearer(hit, nave > 0.02 ? float2(nave, -1.0) : float2(churchSnow(p, u), loadId));
    }
    if (passes.w) {
      float belfry = length(p - belfryPlace) - 0.045;
      hit = nearer(hit, belfry > 0.015 ? float2(belfry, -1.0) : float2(bellShape(p, u), bellId));
    }
    return hit;
  }

  static bool passesBy(float3 origin, float3 ray, float3 place, float radius) {
    float3 to = place - origin;
    float3 away = to - ray * max(dot(to, ray), 0.0);
    return dot(away, away) < radius * radius;
  }

  /// The distance to what has this id, without the rest of the village.
  static float partMap(float3 p, float id) {
    if (id == treeId) return fir(p - float3(0, groundY, 0), treeHeight, 14.0, 1.0);
    if (id == baubleId) return (length(p - baubleCenter(p)) - 0.0145) * 0.8;
    float d = id == snowId ? ground(p) : 1.0;
    for (int i = 0; i < 4; i++) {
      d = min(d, id == pineId ? fir(p - float3(pines[i].x, groundY - 0.03, pines[i].y), pines[i].z, 7.0, float(i) + 5.0)
                              : building(toBuilding(p, i), i).x);
    }
    return d;
  }

  static float detailed(float3 p, float id, constant Uniforms &u) {
    return id == starId ? starShape(p) : id == bellId ? bellShape(p, u) : id == loadId ? churchSnow(p, u) : id >= coatId ? carollerGroup(p, u).x : partMap(p, id);
  }

  static float3 normalAt(float3 p, float id, float size, constant Uniforms &u) {
    float2 e = float2(size, -size);
    return normalize(e.xyy * detailed(p + e.xyy, id, u) + e.yyx * detailed(p + e.yyx, id, u) +
                     e.yxy * detailed(p + e.yxy, id, u) + e.xxx * detailed(p + e.xxx, id, u));
  }

  static float windowLevel(constant Uniforms &u, int index) { return u.windows[index / 4][index % 4]; }

  static float4 houseLevels(constant Uniforms &u) {
    return float4(max(windowLevel(u, 0), windowLevel(u, 1)), max(windowLevel(u, 2), windowLevel(u, 3)),
                  max(windowLevel(u, 4), windowLevel(u, 5)), max(windowLevel(u, 6), windowLevel(u, 7)));
  }

  /// The melody runs up a tree: a wave of light for each note, at a height of 0–1.
  static float noteWave(float up, constant Uniforms &u) {
    float4 away = (up - u.notes * 1.25) / 0.10;
    return dot(exp(-away * away), exp(-u.notes * 0.7));
  }

  /// The little bulbs on the big tree.
  static float3 fairyLights(float3 p, constant Uniforms &u) {
    float height = (p.y - groundY) * 19.0;
    float row = floor(height);
    float reach = firRadius((row + 0.5) / 19.0 / treeHeight, treeHeight);
    float count = max(3.0, floor(reach * 62.0));
    float around = (atan2(p.z, p.x) / 6.28318 + 0.5) * count + 0.5 * fmod(row, 2.0);
    float id = hash(float2(fmod(floor(around), count) + 3.0, row + 7.0));
    float2 away = float2((fract(around) - 0.5 + 0.3 * (id - 0.5)) / count * 6.28318 * length(p.xz), (fract(height) - 0.5) / 19.0);
    float3 color = id < 0.80 ? float3(1.0, 0.60, 0.22) : id < 0.88 ? float3(1.0, 0.12, 0.06) : id < 0.94 ? float3(0.10, 0.75, 0.22) : float3(0.12, 0.34, 1.0);
    float level = 0.75 + 0.25 * sin(u.time * (0.7 + 1.5 * id) + id * 40.0) + 0.5 * u.glow + 3.2 * noteWave((p.y - groundY) / treeHeight, u);
    float d = length(away);
    float shown = smoothstep(0.80, 0.92, length(p.xz) / max(reach, 0.01));
    return color * level * (smoothstep(0.0062, 0.0030, d) * 9.0 + 0.40 * exp(-d * 95.0)) * (0.25 + 0.75 * shown);
  }

  /// Light as it falls on a point of the village.
  static float3 lightAt(float3 p, float3 n, float3 light, float wrap, Village village, constant Uniforms &u) {
    float3 out = toVolume(p + n * 0.020);
    float2 ambient = village.ambient.sample(volumeSampler, out).xy;
    float4 houses = village.windows.sample(volumeSampler, out);
    float contact = mix(0.45, 1.0, saturate(shapeAt(village.shape, p + n * 0.030) / 0.028));

    float lit = saturate((dot(n, light) + wrap) / (1.0 + wrap));
    if (lit > 0.0) lit *= seen(village.shape, p + n * 0.010, light, 0.9, 9.0);
    float3 sum = float3(0.80, 0.93, 1.18) * mix(0.95, 0.42, u.inside) * lit;
    sum += mix(float3(0.07, 0.09, 0.15), float3(0.15, 0.21, 0.35), 0.5 + 0.5 * n.y) * ambient.x * mix(1.0, 0.75, u.inside);
    float3 toTree = normalize(float3(0, groundY + 0.26, 0) - p);
    sum += float3(1.0, 0.58, 0.27) * ambient.y * (0.55 + 0.45 * dot(n, toTree)) * (0.030 + 0.035 * u.glow);
    float4 levels = 0.30 + 1.3 * houseLevels(u);
    for (int i = 0; i < 4; i++) {
      float3 toHouse = normalize(float3(buildings[i].x, groundY + 0.09, buildings[i].y) - p);
      sum += warmLight * houses[i] * levels[i] * (0.6 + 0.4 * dot(n, toHouse)) * 0.022;
    }
    sum += float3(1.0, 0.66, 0.34) * ambient.x * 0.10 * noteWave(saturate((p.y - groundY) / treeHeight), u) * exp(-length(p.xz) * 3.0);
    float3 flashFrom = u.flashFrom.xyz;
    flashFrom.xz = rotate(flashFrom.xz, turned(u.turn));
    sum += u.flash.rgb * ambient.x * (0.30 + 0.70 * saturate(dot(n, flashFrom)));
    return sum * contact;
  }

  /// The glow of a lit room behind a pane, with some depth to it.
  static float3 litRoom(float2 q, float2 view, float seed, float level) {
    float2 deep = q - view * 0.6;
    float lamp = exp(-dot(deep - float2(0.2 * (seed - 0.5), 0.25), deep - float2(0.2 * (seed - 0.5), 0.25)) * 1.6);
    float curtain = smoothstep(0.55, 0.95, abs(q.x) + 0.05 * sin(q.x * 40.0));
    float furniture = smoothstep(-0.45, -0.55, deep.y + 0.25 * step(0.2, deep.x));
    float3 color = mix(float3(0.85, 0.34, 0.09), float3(1.0, 0.72, 0.36), lamp) * (0.35 + 0.95 * lamp);
    color *= 1.0 - 0.75 * furniture;
    color = mix(color, float3(0.62, 0.20, 0.08), curtain * 0.7);
    return color * (0.75 + 3.4 * level);
  }

  // MARK: The room

  static float2 roomScene(float3 p, Village village, constant Uniforms &u) {
    float2 hit = float2(roomAt(village.room, p), -1.0);
    hit = nearer(hit, float2(leaf(p, u.door), leafId));
    return nearer(hit, float2(cat(p, u.time), catId));
  }

  static float roomDetailed(float3 p, float id, constant Uniforms &u) {
    return id == leafId ? leaf(p, u.door) : id == catId ? cat(p, u.time) : id == floorId ? p.y : id == plankId ? roomWalls(p) : roomMap(p).x;
  }

  static float flicker(float time) { return 0.80 + 0.28 * noise(float3(time * 6.0, 1.0, 1.0)) - 0.10 * noise(float3(time * 17.0, 5.0, 1.0)); }

  static float3 roomLightAt(float3 p, float3 n, Village village, constant Uniforms &u) {
    float3 light = village.roomLight.sample(volumeSampler, toRoom(p + n * 0.0045)).xyz;
    float contact = mix(0.45, 1.0, saturate(roomAt(village.room, p + n * 0.007) / 0.0065));
    float3 sum = float3(0.300, 0.205, 0.140) * light.x;
    float3 toFire = normalize(float3(0, 0.020, -roomZ + 0.036) - p);
    sum += float3(1.0, 0.40, 0.12) * light.y * 0.0105 * flicker(u.time) * (0.35 + 0.65 * saturate(dot(n, toFire)));
    float3 toTree = normalize(roomTree + float3(0, 0.05, 0) - p);
    sum += float3(1.0, 0.62, 0.30) * light.z * 0.0022 * (0.45 + 0.55 * dot(n, toTree)) * (1.0 + 1.2 * u.singing);
    // Candles on the shelf.
    for (int side = -1; side <= 1; side += 2) {
      float3 to = float3(0.040 * float(side), 0.094, -roomZ + 0.014) - p;
      float d = dot(to, to);
      sum += float3(1.0, 0.60, 0.26) * 0.00032 / (d + 0.0003) * (0.3 + 0.7 * saturate(dot(n, to / sqrt(d))));
    }
    return sum * contact;
  }

  static float3 leafColor(float3 q, float pixel, thread float &gloss) {
    float streak = fbm(float3(q.x * 700.0, q.y * 36.0, 3.0));
    float boards = abs(fract(q.x * 130.0 + 0.5) - 0.5) / 130.0;
    float3 color = float3(0.17, 0.022, 0.016) * (0.7 + 0.5 * streak) * mix(0.45, 1.0, smoothstep(0.0002, 0.0007 + pixel, boards));
    float braces = min(abs(q.y - 0.024), abs(q.y + 0.024)) - 0.0035;
    color *= 1.0 + 0.35 * smoothstep(pixel, -pixel, braces);
    gloss = 0.05;
    if (q.z > 0.0) {
      float3 w = q - float3(0, 0.014, 0);
      float wreath = abs(length(w.xy) - 0.0100) - 0.0036 - 0.0016 * noise(q * 900.0);
      color = mix(color, float3(0.030, 0.085, 0.030) * (0.4 + 1.2 * noise(q * 1300.0)), smoothstep(pixel, -pixel, wreath));
      float bow = length((float2(abs(w.x) - 0.0032, w.y + 0.0100)) * float2(0.8, 1.3)) - 0.0028;
      color = mix(color, float3(0.40, 0.03, 0.03), smoothstep(pixel, -pixel, bow));
    }
    return color;
  }

  static float3 shadeRoom(float3 p, float3 ray, float id, float pixel, Village village, constant Uniforms &u) {
    if (id < 0.0) {
      float2 exact = roomMap(p);
      p += ray * clamp(exact.x, -0.003, 0.003);
      exact = roomMap(p);
      p += ray * clamp(exact.x, -0.002, 0.002);
      id = exact.y;
    }
    float2 e = float2(clamp(pixel, 0.00025, 0.0012), 0.0);
    e.y = -e.x;
    float3 n = normalize(e.xyy * roomDetailed(p + e.xyy, id, u) + e.yyx * roomDetailed(p + e.yyx, id, u) +
                         e.yxy * roomDetailed(p + e.yxy, id, u) + e.xxx * roomDetailed(p + e.xxx, id, u));
    float3 albedo = 0.4;
    float3 emitted = 0.0;
    float gloss = 0.0;
    float soft = max(pixel, 0.0002);

    if (id == floorId) {
      float board = p.x / 0.0135;
      float edge = min(fract(board), 1.0 - fract(board));
      float seed = hash(float2(floor(board), floor(p.z * 9.0 + 5.0 * hash(float2(floor(board), 2.0)))));
      albedo = mix(float3(0.105, 0.048, 0.021), float3(0.22, 0.115, 0.052), fbm(float3(p.x * 420.0, p.z * 34.0, seed * 9.0))) * (0.75 + 0.45 * seed);
      albedo *= smoothstep(0.0, 0.035, edge) * 0.7 + 0.3;
      gloss = 0.10;
    } else if (id == plankId) {
      bool isSide = abs(n.x) > 0.6 && abs(n.y) < 0.4;
      float along = isSide ? p.z : p.x;
      float across = abs(n.y) > 0.4 ? p.z : p.y;
      float board = across / 0.0145;
      float edge = min(fract(board), 1.0 - fract(board));
      float seed = hash(float2(floor(board), isSide ? 1.0 : 5.0));
      float2 grain = abs(n.y) > 0.4 ? float2(p.x, p.z) : float2(along, p.y);
      albedo = mix(float3(0.20, 0.105, 0.048), float3(0.38, 0.225, 0.115), fbm(float3(grain.x * 40.0, grain.y * 520.0, seed * 7.0))) * (0.78 + 0.35 * seed);
      float knot = noise(float3(along * 60.0, floor(board) * 3.0, seed * 20.0));
      albedo *= 1.0 - 0.5 * smoothstep(0.86, 0.95, knot);
      albedo *= smoothstep(0.0, 0.05, edge) * 0.65 + 0.35;
      if (isSide) {
        // The windows, with the night outside.
        float2 pane = float2(abs(p.z) - 0.0806, p.y - 0.0884);
        float opening = box(pane, float2(0.023, 0.032));
        float bars = min(abs(pane.x), abs(pane.y - 0.006)) - 0.0012;
        albedo = mix(albedo, float3(0.55, 0.50, 0.42), smoothstep(soft, -soft, opening - 0.0050));
        float glass = smoothstep(soft, -soft, opening) * smoothstep(-soft, soft, bars);
        float2 far = pane - ray.zy / max(abs(ray.x), 0.2) * 0.05;
        float flakes = smoothstep(0.80, 0.90, noise(float3(far.x * 420.0, far.y * 420.0 + u.time * 5.0, 1.0)));
        float frost = smoothstep(0.55, 1.2, length(pane / float2(0.023, 0.032))) * (0.4 + 0.6 * noise(p * 700.0));
        float3 night = mix(float3(0.020, 0.035, 0.085), float3(0.050, 0.075, 0.150), smoothstep(0.03, -0.03, far.y)) + 0.16 * flakes;
        emitted = (mix(night, float3(0.12, 0.17, 0.27), frost) + u.flash.rgb * 0.30) * glass;
        albedo *= 1.0 - glass;
        // Curtains.
        float drape = abs(abs(pane.x) - 0.026) - 0.0055 - 0.0018 * sin(p.y * 90.0);
        float hung = smoothstep(soft, -soft, max(drape, abs(pane.y + 0.002) - 0.040));
        float fold = 0.55 + 0.45 * sin(pane.x * 2600.0);
        albedo = mix(albedo, float3(0.30, 0.035, 0.030) * fold, hung);
        emitted *= 1.0 - hung;
      }
    } else if (id == beamId) {
      albedo = mix(float3(0.050, 0.024, 0.011), float3(0.130, 0.066, 0.031), fbm(p * float3(60.0, 420.0, 420.0)));
      gloss = 0.05;
    } else if (id == stoneId) {
      float3 q = p * float3(82.0, 125.0, 82.0);
      q.x += 0.5 * fmod(abs(floor(q.y)), 2.0);
      float seed = hash(floor(q));
      albedo = mix(float3(0.17, 0.145, 0.125), float3(0.33, 0.30, 0.265), seed) * (0.65 + 0.6 * fbm(p * 380.0));
      float2 joint = min(fract(q.xy), 1.0 - fract(q.xy));
      albedo *= 0.45 + 0.55 * smoothstep(0.02, 0.10, min(joint.x, joint.y));
      // Soot around the fire.
      albedo *= 0.22 + 0.78 * smoothstep(0.026, 0.052, length(float2(p.x, max(p.y - 0.026, 0.0)))) * smoothstep(-roomZ + 0.018, -roomZ + 0.028, p.z);
    } else if (id == fabricId) {
      float weave = noise(p * 1500.0);
      albedo = float3(0.060, 0.115, 0.085) * (0.6 + 0.7 * weave);
      float seam = smoothstep(0.62, 0.70, noise(p * 120.0));
      albedo *= 1.0 - 0.15 * seam;
    } else if (id == rugId) {
      float3 q = (p - float3(0.004, 0, -0.060)) * float3(1.0, 1.0, 1.45);
      float ring = length(q.xz) / 0.056;
      float around = atan2(q.z, q.x);
      float wave = abs(fract(ring * 5.0 + 0.05 * sin(around * 18.0)) - 0.5) * 2.0;
      float pattern = smoothstep(0.5 - soft * 250.0, 0.5 + soft * 250.0, wave);
      albedo = mix(float3(0.26, 0.030, 0.028), float3(0.50, 0.42, 0.30), pattern * smoothstep(0.16, 0.20, ring));
      albedo = mix(albedo, float3(0.05, 0.08, 0.07), smoothstep(0.86, 0.88, ring));
      albedo *= 0.65 + 0.6 * noise(p * 1400.0);
    } else if (id == leafId) {
      albedo = leafColor(toLeaf(p, u.door), soft, gloss);
    } else if (id == needleId) {
      float needles = noise(p * 1900.0);
      albedo = mix(float3(0.014, 0.045, 0.020), float3(0.060, 0.130, 0.048), fbm(p * 260.0)) * (0.5 + 1.0 * needles);
      n = normalize(n + (float3(needles, noise(p * 1300.0 + 9.0), noise(p * 1300.0 + 17.0)) - 0.5) * 0.8);
      // Bulbs, on the tree and in the garland and the wreath.
      float3 cell = floor(p * 95.0);
      float3 offset = (float3(hash(cell), hash(cell + 7.0), hash(cell + 13.0)) - 0.5) * 0.5;
      float bulb = length(fract(p * 95.0) - 0.5 - offset) / 95.0;
      float seed = hash(cell + 3.0);
      float3 tint = seed > 0.93 ? float3(1.0, 0.12, 0.06) : seed > 0.86 ? float3(0.15, 0.40, 1.0) : float3(1.0, 0.62, 0.24);
      float wave = noteWave(saturate((p.y - 0.01) / roomTreeHeight), u);
      emitted = tint * step(0.35, seed) * (smoothstep(0.0013, 0.0006, bulb) * 5.0 + 0.45 * exp(-bulb * 650.0)) * (0.8 + 0.25 * sin(u.time * 1.4 + seed * 40.0) + 2.0 * wave);
    } else if (id == metalId) {
      float seed = hash(floor(p * 60.0));
      albedo = seed < 0.5 ? float3(0.50, 0.030, 0.030) : float3(0.75, 0.45, 0.14);
      gloss = 1.2;
    } else if (id == booksId) {
      float cell = floor((p.z - 0.052) / 0.0036);
      float seed = hash(float2(cell, floor(p.y / 0.0215)));
      albedo = seed < 0.25 ? float3(0.24, 0.045, 0.035) : seed < 0.5 ? float3(0.045, 0.085, 0.15) : seed < 0.75 ? float3(0.075, 0.13, 0.075) : float3(0.36, 0.25, 0.12);
      float band = abs(fract(p.y / 0.0215 + 0.1) - 0.55) - 0.03;
      albedo = mix(albedo, float3(0.55, 0.40, 0.16), 0.7 * smoothstep(0.01, 0.0, band) * step(0.4, fract(seed * 9.0)));
    } else if (id == waxId) {
      albedo = p.z < -0.10 ? float3(0.72, 0.66, 0.52) : float3(0.55, 0.52, 0.47);
      emitted = p.z < -0.10 ? float3(1.0, 0.50, 0.18) * 0.5 * smoothstep(0.080, 0.092, p.y) : 0.0;
      gloss = 0.15;
    } else if (id == stockingId) {
      float cuff = smoothstep(0.0555, 0.0565, p.y) * smoothstep(0.09, 0.08, p.y);
      albedo = mix(float3(0.34, 0.025, 0.025), float3(0.66, 0.62, 0.56), cuff) * (0.7 + 0.5 * noise(p * 1700.0));
    } else if (id == logId) {
      albedo = float3(0.050, 0.030, 0.020) * (0.5 + noise(p * 700.0));
      float ember = smoothstep(0.48, 0.80, fbm(p * 330.0 + float3(0, u.time * 0.12, 0)));
      emitted = float3(1.0, 0.24, 0.04) * ember * 2.8 * flicker(u.time + 3.0);
    } else if (id == presentId) {
      float seed = p.y > 0.0171 ? 0.9 : p.x < -0.074 ? 0.5 : 0.1;
      albedo = seed > 0.8 ? float3(0.55, 0.50, 0.42) : seed > 0.3 ? float3(0.045, 0.14, 0.085) : float3(0.38, 0.035, 0.035);
      float2 middle = seed > 0.8 ? float2(-0.061, -0.041) : seed > 0.3 ? float2(-0.088, -0.036) : float2(-0.060, -0.040);
      float ribbon = min(abs(p.x - middle.x), abs(p.z - middle.y)) - 0.0011;
      albedo = mix(albedo, seed > 0.8 ? float3(0.45, 0.04, 0.04) : float3(0.70, 0.50, 0.18), smoothstep(soft, -soft, ribbon));
      gloss = 0.12;
    } else if (id == catId) {
      float3 q = p - catPlace;
      float3 h = q - float3(0.0098, 0.0162, 0.0062);
      h.xz = rotate(h.xz, turned(0.12 * sin(u.time * 0.6)));
      bool isHead = length(h) < 0.0085;
      float stripes = smoothstep(0.1, 0.6, sin(isHead ? h.x * 2600.0 : q.x * 1500.0 + 1.5 * noise(q * 300.0)));
      albedo = mix(float3(0.40, 0.185, 0.065), float3(0.21, 0.080, 0.026), stripes * (isHead ? smoothstep(0.0005, 0.003, h.y) : 1.0));
      // A white chest, muzzle and paws.
      float white = isHead ? smoothstep(0.0030, 0.0022, length(h.xy - float2(0, -0.0022))) * step(0.0, h.z) : smoothstep(0.0025, 0.0010, q.y) + smoothstep(0.0036, 0.0022, abs(q.x - 0.0092)) * step(0.004, q.z);
      albedo = mix(albedo, float3(0.62, 0.57, 0.50), saturate(white));
      if (isHead && h.z > 0.002) {
        // It blinks, slowly.
        float blink = smoothstep(0.93, 0.97, sin(u.time * 0.9));
        float2 eye = float2(abs(h.x) - 0.0021, h.y - 0.0004);
        float open = length(eye * float2(1.0, 1.15 + 5.0 * blink)) - 0.00105;
        float3 iris = mix(float3(0.42, 0.50, 0.10), float3(0.01), smoothstep(0.00045, 0.00030, abs(eye.x)));
        albedo = mix(albedo, iris, smoothstep(0.0002, -0.0002, open));
        emitted += float3(0.20, 0.22, 0.04) * smoothstep(0.0001, -0.0003, open) * smoothstep(0.00030, 0.00045, abs(eye.x));
        albedo = mix(albedo, float3(0.45, 0.16, 0.13), smoothstep(0.0008, 0.0005, length(h.xy - float2(0, -0.0010))));
      }
      albedo *= 0.75 + 0.5 * noise(p * float3(2600.0, 1100.0, 2600.0));
    }

    float3 color = albedo * roomLightAt(p, n, village, u) + emitted;
    if (gloss > 0.0) {
      float3 mirrored = reflect(ray, n);
      float3 toFire = normalize(float3(0, 0.022, -roomZ + 0.034) - p);
      color += float3(1.0, 0.45, 0.15) * gloss * (0.9 * pow(saturate(dot(mirrored, toFire)), 18.0) + 0.10) * roomAt(village.room, p + n * 0.02) / 0.02;
    }
    return color;
  }

  /// The flames, and the haze of light around them and the candles.
  static float3 fireLight(float3 origin, float3 ray, float end, constant Uniforms &u) {
    float3 color = 0.0;
    float3 middle = float3(0, 0.026, -roomZ + 0.024);
    float3 size = float3(0.021, 0.026, 0.012);
    float3 a = (middle - size - origin) / ray;
    float3 b = (middle + size - origin) / ray;
    float from = max(max(max(min(a.x, b.x), min(a.y, b.y)), min(a.z, b.z)), 0.0);
    float to = min(min(min(max(a.x, b.x), max(a.y, b.y)), max(a.z, b.z)), end);
    if (from < to) {
      float step = (to - from) / 12.0;
      for (int i = 0; i < 12; i++) {
        float3 p = origin + ray * (from + (float(i) + 0.5) * step);
        float3 q = (p - middle) / size;
        float up = q.y * 0.5 + 0.5;
        q.x += 0.35 * up * (noise(float3(u.time * 2.2, p.y * 60.0, 3.0)) - 0.5);
        float turbulence = fbm(float3(p.x * 150.0, p.y * 85.0 - u.time * 3.4, p.z * 150.0 + u.time * 0.4));
        float body = turbulence * 1.55 - up * 1.15 - 0.75 * q.x * q.x - 0.35 * q.z * q.z + 0.05;
        float density = smoothstep(0.0, 0.45, body) * smoothstep(0.02, 0.16, up);
        float3 heat = mix(float3(1.0, 0.17, 0.02), float3(1.0, 0.68, 0.26), smoothstep(0.15, 0.75, body));
        color += heat * density * step * 260.0;
      }
    }
    float3 toFire = middle - origin;
    float away = length(toFire - ray * clamp(dot(toFire, ray), 0.0, end + 0.02));
    color += float3(1.0, 0.36, 0.10) * (0.10 * exp(-away * 38.0)) * flicker(u.time);
    for (int side = -1; side <= 1; side += 2) {
      float3 flame = float3(0.040 * float(side), 0.0955 + 0.0004 * sin(u.time * 9.0 + float(side)), -roomZ + 0.012);
      float along = dot(flame - origin, ray);
      if (along < 0.0 || along > end + 0.006) continue;
      float3 d = origin + ray * along - flame;
      d.y *= d.y > 0.0 ? 0.36 : 0.8;
      float r = length(d);
      color += float3(1.0, 0.70, 0.32) * (smoothstep(0.0021, 0.0008, r) * 3.0 + 0.20 * exp(-r * 230.0));
    }
    return color;
  }

  /// Looks into the room along a ray in the house's coordinates. `left` is where the ray went out
  /// through the door, or negative. `depth` is how far it went otherwise.
  static float3 roomView(float3 origin, float3 ray, float pixelSlope, float before, float3 light, bool fromOutside,
                         Village village, constant Uniforms &u, thread float &left) {
    left = -1.0;
    float t = 0.0;
    float2 hit = float2(1.0, -1.0);
    for (int step = 0; step < 96; step++) {
      float3 p = origin + ray * t;
      if (p.z > roomZ + 0.0085 && ray.z > 0.0) {
        left = t;
        return fireLight(origin, ray, t, u);
      }
      hit = roomScene(p, village, u);
      if (hit.x < 0.00030 + 0.35 * pixelSlope * (before + t)) break;
      t += hit.x;
    }
    float3 p = origin + ray * t;
    float pixel = pixelSlope * (before + t);
    if (fromOutside && hit.y == leafId && toLeaf(p, u.door).z > 0.0012) {
      // The outer side of the door is lit by the village.
      float gloss;
      float3 albedo = leafColor(toLeaf(p, u.door), max(pixel, 0.0002), gloss);
      float2 way = turned(u.door * 1.85);
      float3 n = float3(way.y, 0, way.x);
      float2 back = float2(buildingTurns[roomHouse].x, -buildingTurns[roomHouse].y);
      float3 place = float3(p.x, p.y, max(p.z, 0.158) + 0.004);
      n.xz = rotate(n.xz, back);
      place.xz = rotate(place.xz, back);
      place += float3(buildings[roomHouse].x, groundY, buildings[roomHouse].y);
      return mix(albedo * lightAt(place, n, light, 0.0, village, u) * 1.2, shadeRoom(p, ray, hit.y, pixel, village, u), saturate(u.door * 1.5));
    }
    return shadeRoom(p, ray, hit.y, pixel, village, u) + fireLight(origin, ray, t, u);
  }

  // MARK: The village's surfaces

  static float3 shadeVillage(float3 p, float3 ray, float id, float pixel, float before, float3 light, Village village, constant Uniforms &u) {
    // The textures only find the neighbourhood; the exact surface is computed here, once.
    if (id < 0.0) {
      float2 exact = villageMap(p);
      p += ray * clamp(exact.x, -0.008, 0.008);
      exact = villageMap(p);
      p += ray * clamp(exact.x, -0.006, 0.006);
      id = exact.y;
    }
    float3 n = normalAt(p, id, clamp(pixel, 0.0010, 0.0050), u);
    float near = smoothstep(0.0050, 0.0012, pixel);

    float3 albedo = float3(0.70, 0.74, 0.80);
    float3 emitted = 0.0;
    float gloss = 0.0;
    float rough = 0.5;
    float wrap = 0.0;

    if (id == snowId || id == loadId) {
      wrap = 0.30;
      float3 grain = float3(noise(p * 260.0), noise(p * 260.0 + 31.0), noise(p * 260.0 + 57.0)) - 0.5;
      n = normalize(n + grain * 0.38 * near);
      albedo *= 0.90 + 0.14 * fbm(p * 30.0);
      float glint = hash(floor(p * 640.0));
      float grainOfIce = smoothstep(0.42, 0.10, length(fract(p * 640.0) - 0.5));
      float3 facet = normalize(float3(glint, hash(float2(glint, 3.1)), hash(float2(glint, 7.7))) - 0.5);
      emitted = pow(saturate(dot(facet, normalize(light - ray))), 40.0) * step(0.90, glint) * grainOfIce * 2.2 * near;
    } else if (id == starId) {
      return float3(1.0, 0.70, 0.30) * (1.6 + 1.6 * saturate(dot(n, light)) + 0.6 * u.glow + 3.0 * noteWave(1.02, u)) + 0.6 * pow(saturate(dot(reflect(ray, n), light)), 12.0);
    } else if (id == treeId || id == pineId) {
      float needles = noise(float3(p.x * 330.0, p.y * 150.0, p.z * 330.0));
      float clump = fbm(p * 46.0);
      albedo = mix(float3(0.012, 0.040, 0.018), float3(0.055, 0.115, 0.045), clump) * (0.55 + 0.9 * needles);
      n = normalize(n + (float3(needles, noise(p * 210.0 + 9.0), noise(p * 210.0 + 17.0)) - 0.5) * 0.9);
      float cover = smoothstep(0.30, 0.75, n.y + 0.45 * (fbm(p * 60.0 + 4.0) - 0.5)) * (0.75 + 0.25 * needles) * (id == pineId ? 0.92 : 0.70);
      albedo = mix(albedo, float3(0.78, 0.82, 0.88), cover);
      wrap = 0.18 * cover;
      gloss = 0.03 * (1.0 - cover);
      if (id == treeId) emitted = fairyLights(p, u);
    } else if (id == baubleId) {
      float kind = hash(floor(baubleCenter(p) * 50.0));
      albedo = kind < 0.45 ? float3(0.42, 0.018, 0.022) : kind < 0.8 ? float3(0.75, 0.42, 0.12) : float3(0.55, 0.58, 0.62);
      gloss = 0.9;
      rough = 0.12;
    } else if (id == trimId) {
      float grain = fbm(float3(p.x * 40.0, p.y * 190.0, p.z * 40.0));
      albedo = mix(float3(0.060, 0.034, 0.020), float3(0.17, 0.10, 0.055), grain);
      gloss = 0.02;
    } else if (id == brickId) {
      float row = floor(p.y * 150.0);
      float2 brick = float2(fract((p.x + p.z) * 60.0 + 0.5 * fmod(abs(row), 2.0)), fract(p.y * 150.0));
      float mortar = smoothstep(0.10, 0.02, min(brick.x, 1.0 - brick.x)) + smoothstep(0.14, 0.04, min(brick.y, 1.0 - brick.y));
      albedo = mix(float3(0.24, 0.075, 0.045) * (0.7 + 0.6 * hash(floor(p * 90.0))), float3(0.34, 0.31, 0.28), saturate(mortar) * near);
    } else if (id == bellId) {
      albedo = float3(0.42, 0.25, 0.09) * (0.7 + 0.5 * fbm(p * 60.0));
      gloss = 0.8;
      rough = 0.25;
      emitted = float3(0.20, 0.11, 0.035) * (0.25 + 0.6 * saturate(dot(reflect(ray, n), normalize(float3(-0.3, -0.4, 0.8))))) * (1.0 + 2.0 * min(abs(u.bell), 0.5));
    } else if (id == bookId) {
      albedo = float3(0.62, 0.58, 0.48);
    } else if (id >= coatId) {
      int nearest = 0;
      for (int i = 1; i < 3; i++) {
        if (length(p.xz - carollers[i].xy) < length(p.xz - carollers[nearest].xy)) nearest = i;
      }
      float3 q = toCaroller(p, nearest, u);
      float3 coats[3] = { float3(0.24, 0.020, 0.026), float3(0.030, 0.075, 0.050), float3(0.035, 0.055, 0.13) };
      float knit = 0.75 + 0.5 * noise(q * float3(60.0, 26.0, 60.0));
      if (id == skinId) {
        albedo = float3(0.62, 0.36, 0.25);
        albedo = mix(albedo, float3(0.70, 0.22, 0.16), 0.55 * exp(-dot(float2(abs(q.x) - 0.055, q.y - 0.795), float2(abs(q.x) - 0.055, q.y - 0.795)) * 900.0));
        if (q.z > 0.0 && q.y > 0.7) {
          float eyes = length(float2(abs(q.x) - 0.036, q.y - 0.838)) - 0.0105;
          float mouth = length((q.xy - float2(0.0, 0.765)) * float2(1.0, 0.75)) - 0.010 - 0.022 * u.singing;
          albedo *= 0.06 + 0.94 * smoothstep(-0.002, 0.004, min(eyes, mouth));
        }
        wrap = 0.25;
      } else if (id == woolId) {
        albedo = (q.y < 0.76 ? coats[(nearest + 1) % 3] * 1.6 + 0.03 : q.y > 0.965 ? float3(0.62, 0.60, 0.56) : coats[(nearest + 2) % 3] * 1.3) * knit;
      } else {
        float button = q.z > 0.0 ? smoothstep(0.014, 0.010, length(float2(q.x, fract(q.y * 7.0) / 7.0 - 0.07))) : 0.0;
        albedo = mix(coats[nearest] * (0.8 + 0.4 * noise(q * 90.0)), float3(0.45, 0.32, 0.12), button);
      }
    } else {
      int index = int(id - wallId);
      float3 q = toBuilding(p, index);
      float3 facing = n;
      facing.xz = rotate(facing.xz, buildingTurns[index]);
      float3 view = ray;
      view.xz = rotate(view.xz, buildingTurns[index]);
      float wall = buildings[index].w;
      float width = buildings[index].z;
      if (index == roomHouse && facing.z > 0.5 && box(float2(q.x, q.y - doorSize.y + 0.002), doorSize) < 0.0) {
        float left;
        return roomView(q, view, pixel / max(before, 0.05), before, light, true, village, u, left);
      }
      bool isSide = abs(facing.x) > abs(facing.z);
      bool isTower = index == 0 && q.z > buildingDepth(0) * 1.02 && abs(q.x) < 0.056;
      float along = isSide ? q.z : q.x;
      float lookAlong = isSide ? view.z : view.x;
      float3 paint[4] = {
        float3(0.50, 0.46, 0.40), float3(0.26, 0.040, 0.028), float3(0.13, 0.17, 0.19), float3(0.33, 0.175, 0.060)
      };
      // Boards: their edges catch the light, and the paint has weathered.
      float board = q.y / 0.0135;
      float edge = fract(board);
      float streak = fbm(float3(along * 26.0, q.y * 260.0, float(index) * 7.0));
      albedo = paint[index] * (0.62 + 0.62 * streak) * (0.82 + 0.30 * hash(float2(floor(board), float(index))));
      albedo *= mix(1.0, smoothstep(0.0, 0.16, edge), 0.75 * near + 0.15);
      n.y += (0.30 - 0.5 * smoothstep(0.75, 1.0, edge)) * near * 0.5;
      n = normalize(n);
      albedo = mix(albedo, float3(0.74, 0.78, 0.84), smoothstep(0.022, 0.0, q.y + 0.012 * noise(p * 70.0)) * 0.9);

      float2 paneSize = isTower ? float2(0.017, 0.026) : float2(0.023, 0.032);
      float2 pane = float2(abs(along) - (isSide ? width * 0.62 : width * 0.52), q.y - wall * 0.52);
      if (isTower) pane = float2(isSide ? q.z - buildingDepth(0) * 0.95 : q.x, q.y - 0.215);
      if (abs(facing.y) < 0.4) {
        float2 inPane = pane / paneSize;
        float frame = box(pane, paneSize + 0.0065);
        float opening = box(pane, paneSize);
        float bars = min(abs(pane.x), abs(pane.y - 0.006)) - 0.0014;
        float soft = max(pixel * 0.7, 0.0004);
        float inFrame = smoothstep(soft, -soft, frame);
        float glass = smoothstep(soft, -soft, opening) * smoothstep(-soft, soft, bars);
        // The frame stands out: lit from above, with a shadow below it.
        float under = smoothstep(0.010, 0.0, abs(pane.y + paneSize.y + 0.011)) * smoothstep(paneSize.x + 0.010, paneSize.x, abs(pane.x));
        albedo *= 1.0 - 0.6 * under * (1.0 - inFrame);
        albedo = mix(albedo, float3(0.52, 0.49, 0.43) * (0.75 + 0.35 * smoothstep(-1.2, 1.2, inPane.y)), inFrame);
        float sill = smoothstep(0.004, 0.0, abs(pane.y + paneSize.y - 0.001)) * smoothstep(paneSize.x + 0.004, paneSize.x, abs(pane.x));
        albedo = mix(albedo, float3(0.82, 0.86, 0.92), sill);
        int window = index * 2 + (along > 0.0 ? 1 : 0);
        float level = isTower ? max(windowLevel(u, 0), windowLevel(u, 1)) : windowLevel(u, window);
        float2 sight = float2(lookAlong, view.y) / max(abs(isSide ? view.x : view.z), 0.25);
        float3 room = litRoom(inPane, sight, hash(float2(window, isSide ? 1.0 : 2.0)), level);
        float frost = smoothstep(0.55, 1.25, length(inPane)) * (0.35 + 0.5 * noise(p * 220.0));
        emitted = mix(room, float3(0.34, 0.27, 0.22) * (0.6 + 1.4 * level), frost) * glass * (1.0 - sill);
        albedo *= 1.0 - 0.95 * glass;
        gloss = 0.06 * glass;
        rough = mix(0.5, 0.08, glass);
        // Light on the frame and the boards around the window.
        emitted += warmLight * exp(-max(opening, 0.0) * 60.0) * (0.05 + 0.40 * level) * (1.0 - glass);

        if (!isSide && !isTower && index != 0 && !(index == roomHouse && facing.z > 0.0)) {
          float2 q2 = float2(along, q.y - 0.040);
          float door = box(q2, float2(0.020, 0.044));
          float inDoor = smoothstep(soft, -soft, door - 0.005);
          float3 leaf = float3(0.10, 0.030, 0.018) * (0.7 + 0.5 * streak) * (0.6 + 0.4 * smoothstep(0.0008, 0.0025, abs(fract(q2.x * 130.0) - 0.5) * 0.0077));
          float wreath = abs(length(q2 - float2(0, 0.016)) - 0.0095) - 0.0036;
          leaf = mix(leaf, float3(0.03, 0.10, 0.035) * (0.5 + noise(p * 500.0)), smoothstep(soft, -soft, wreath));
          albedo = mix(albedo, mix(float3(0.50, 0.47, 0.41), leaf, smoothstep(soft, -soft, door)), inDoor);
          emitted *= 1.0 - inDoor;
        }
      }
    }

    float3 color = albedo * lightAt(p, n, light, wrap, village, u);
    float3 mirrored = reflect(ray, n);
    float shine = pow(saturate(dot(mirrored, light)), 2.0 / (rough * rough + 0.002));
    if (id == baubleId) {
      float2 ambient = village.ambient.sample(volumeSampler, toVolume(p + n * 0.02)).xy;
      float3 around = mix(float3(0.03, 0.035, 0.05), float3(0.22, 0.28, 0.42), smoothstep(-0.3, 0.7, mirrored.y)) * ambient.x * 1.6;
      around += float3(1.0, 0.55, 0.22) * 0.9 * pow(noise(mirrored * 5.0), 4.0);
      color = albedo * 0.25 * lightAt(p, n, light, 0.0, village, u) + (albedo * 1.2 + 0.05) * around + shine * 1.6;
    } else {
      color += shine * gloss;
    }
    return color + emitted;
  }

  // MARK: Snow in the air

  /// Flakes on nested cylinders around the globe's axis. Turning the cylinders whirls the snow, and
  /// each flake is a ball in space, so the rows never show.
  static float snowfall(float3 origin, float3 ray, float2 range, float pixelSlope, constant Uniforms &u) {
    float sum = 0.0;
    float a = max(dot(ray.xz, ray.xz), 1e-5);
    float b = dot(origin.xz, ray.xz) / a;
    float density = 0.30 + 0.70 * u.swirl;
    for (int shell = 0; shell < 10; shell++) {
      float radius = 0.09 + 0.090 * float(shell);
      float h = b * b - (dot(origin.xz, origin.xz) - radius * radius) / a;
      if (h < 0.0) continue;
      h = sqrt(h);
      float count = floor(6.28318 * radius / 0.082);
      float seed = hash(float2(float(shell) + 1.7, 4.1));
      float spin = u.spin * (1.35 - 0.8 * radius) + seed * 6.28318;
      float drop = u.fall * (0.7 + 0.6 * seed) + seed * 9.0;
      for (int side = -1; side <= 1; side += 2) {
        float t = -b + float(side) * h;
        if (t < range.x || t > range.y) continue;
        float3 p = origin + ray * t;
        float2 grid = float2((atan2(p.z, p.x) + spin) / 6.28318 * count, (p.y + drop) / 0.088);
        float2 cell = floor(grid);
        float2 id = float2(cell.x - count * floor(cell.x / count) + float(shell) * 31.0, fmod(cell.y, 512.0));
        float seedA = hash(id + 0.5);
        float seedB = hash(id.yx + 17.3);
        float size = (0.0032 + 0.0050 * seedB * seedB * seedB) * smoothstep(seedA - 0.06, seedA + 0.06, density);
        if (size <= 0.0) continue;
        float2 center = cell + 0.5 + 0.30 * sin(float2(seedA, seedB) * 40.0 + u.time * (0.5 + seedB));
        float angle = center.x / count * 6.28318 - spin;
        float3 flake = float3(cos(angle) * radius, center.y * 0.088 - drop, sin(angle) * radius);
        float3 to = flake - origin;
        float away = length(to - ray * dot(to, ray));
        // Flakes right in front of the lens, or smaller than a pixel, spread the same light wider.
        float shown = max(size, pixelSlope * t) + 0.014 * smoothstep(0.34, 0.06, t) * u.inside;
        float light = min(1.0, size * size / (shown * shown) * 1.6);
        // Seen edge-on, a cylinder's cells are too narrow to hold a whole flake.
        float edgeOn = abs(dot(p.xz, ray.xz)) / radius;
        sum += smoothstep(0.25, 0.5, edgeOn) * smoothstep(shown, shown * 0.25, away) * light * (0.45 + 0.55 * seedB) *
          smoothstep(0.97, 0.90, length(flake)) * smoothstep(0.03, 0.12, t + 1.0 - u.inside);
      }
    }
    return sum;
  }

  /// The church's snow coming down, piece by piece: lumps drop from the eaves when the slide brings
  /// them there, the small ones held up by the air, with powder drifting after them.
  static float3 avalanche(float3 color, float3 origin, float3 ray, float end, constant Uniforms &u) {
    float3 o = toBuilding(origin, 0);
    float3 d = ray;
    d.xz = rotate(d.xz, buildingTurns[0]);
    float2 slope = roofSlope(0);
    float eave = buildings[0].z * 1.24;
    float len = eave / slope.y;
    float top = ridgeHeight(0) - eave * slope.x / slope.y + 0.012;
    float reach = buildingDepth(0) * 1.10;
    float3 snow = float3(0.60, 0.68, 0.80);
    float facing = smoothstep(0.10, 0.45, abs(d.x));
    float narrow = max(0.45, abs(d.x) / length(d.xz));
    for (int plane = 0; plane < 8; plane++) {
      float side = plane < 4 ? -1.0 : 1.0;
      float layer = float(plane % 4);
      float at = (side * (eave + 0.003 + 0.013 * layer) - o.x) / d.x;
      if (at < 0.0 || at > end + 0.004) continue;
      float3 p = o + d * at;
      if (abs(p.z) > reach + 0.12 || p.y > top + 0.03 || p.y < -0.06) continue;

      // Wide enough for a whole lump: only this column is looked at.
      float width = 0.0220;
      float column = floor(p.z / width + 0.37 * layer);
      for (int k = 0; k < 12; k++) {
        float seed = hash(float2(column, float(plane) * 7.0 + float(k)));
        float place = (column - 0.37 * layer + 0.36 + 0.28 * fract(seed * 37.0)) * width;
        // Further away than the biggest lump reaches: most of them are.
        if (abs(place) > reach || abs(p.z - place) * narrow > 0.0132) continue;
        // It lies this far up the roof, so it gets to the edge when the slide is this long.
        float away = len * (float(k) + seed) / 12.0;
        float2 one = piece(int(away / len * 3.0), int((place + reach) / (2.0 * reach) * 5.0 + 0.7 * (seed - 0.5)), side, u);
        float fallen = u.dust - (one.x + 0.55 + sqrt(away / one.y));
        if (fallen < 0.0 || fallen > 3.2) continue;
        float other = hash(float2(seed * 91.0, float(k) + 3.0));
        float big = other * other * other;
        float drag = mix(5.5, 1.3, big) * (0.8 + 0.4 * seed);
        float speed = 0.42 / drag;
        float drop = speed * (fallen - (1.0 - exp(-drag * fallen)) / drag);
        float sway = (1.0 - big) * 0.004 * sin(fallen * (2.0 + 2.5 * seed) + seed * 40.0) * smoothstep(0.0, 0.8, fallen);
        float size = 0.0012 + 0.0058 * big;
        float2 to = p.zy - float2(place + sway, top - drop);
        // As round from the side as from the front.
        to.x *= narrow;
        if (dot(to, to) > 1.7 * size * size) continue;
        size *= 0.70 + 0.6 * noise(float3(to * 300.0, seed * 50.0));
        // Gone into the snow on the ground.
        float left = smoothstep(-0.035, -0.015, top - drop);
        color = mix(color, snow * (0.85 + 0.3 * seed), smoothstep(size, size * 0.45, length(to)) * left * 0.92);
      }

      float powder = 0.0;
      for (int i = 0; i < 5; i++) {
        // From when the lowest piece moves until the highest one is gone.
        float2 one = piece(0, i, side, u);
        float2 last = piece(2, i, side, u);
        float pours = last.x + sqrt(len / last.y) - one.x;
        float since = u.dust - one.x - 0.60;
        if (since < 0.0 || since > pours + 4.0) continue;
        float middle = ((float(i) + 0.5) / 5.0 * 2.0 - 1.0) * reach;
        float wide = 0.034 + 0.012 * min(since, 3.0);
        float near = exp(-(p.z - middle) * (p.z - middle) / (wide * wide));
        if (near < 0.004) continue;
        float pouring = smoothstep(0.0, 0.5, since) * smoothstep(pours + 1.6, pours, since);
        float falling = top - 0.13 * since * since;
        powder += near * pouring * 0.55 * smoothstep(falling - 0.03, falling + 0.05, p.y) * smoothstep(top + 0.012, top - 0.02, p.y);
        float landed = since - 1.0;
        if (landed > 0.0) {
          float high = 0.016 + 0.050 * (1.0 - exp(-landed * 1.1));
          powder += near * 0.85 * exp(-max(p.y + 0.012, 0.0) / high * 1.5) * smoothstep(0.0, 0.6, landed) * smoothstep(pours + 2.8, pours * 0.5 + 0.6, landed);
        }
      }
      if (powder > 0.01) {
        float drift = fbm(float3(p.z * 21.0 + 0.10 * u.dust, p.y * 21.0 + u.dust * 0.9, layer * 2.3 + u.dust * 0.25));
        color = mix(color, snow, saturate(powder) * smoothstep(0.28, 0.72, drift) * (0.25 + 0.75 * facing) * 0.30);
      }
    }
    return color;
  }

  // MARK: Fireworks

  /// The fireworks along a ray that hits nothing. A burst is a ball of stars that slows down as it
  /// grows and sinks. Its stars are found on the ball itself, where the ray goes in and out, and
  /// again on smaller balls of a moment ago, which make the trails.
  static float3 fireworks(float3 origin, float3 ray, float pixelSlope, constant Uniforms &u) {
    float3 sum = 0.0;
    for (int i = 0; i < 12; i++) {
      Firework one = u.fireworks[i];
      bool isWillow = one.isWillow > 0.5;
      float life = isWillow ? 3.6 : 2.4;
      if (one.age > life || one.age < -1.3) continue;
      float3 to = one.place - origin;
      float along = dot(to, ray);
      if (along <= 0.0) continue;
      float pixel = pixelSlope * along;

      if (one.age < 0.0) {
        // The rocket: a spark with a tail, slowing down towards the top, not quite straight.
        for (int k = 0; k < 7; k++) {
          float left = -(one.age - 0.035 * float(k)) / 1.2;
          if (left > 1.0) break;
          float3 p = to - float3(one.reach * 0.35 * (one.seed - 0.5) * left + one.reach * 0.02 * sin(left * 22.0), one.reach * 2.2 * left * left + one.reach * 0.35 * left, 0.0);
          float d = length(p - ray * dot(p, ray));
          float size = max(pixel * 1.6, one.reach * 0.020) * (1.0 - 0.08 * float(k));
          sum += float3(1.0, 0.72, 0.38) * exp(-d * d / (size * size)) * (k == 0 ? 3.0 : 1.3 / float(k));
        }
        continue;
      }

      float away = length(to - ray * along) / one.reach;
      sum += mix(float3(1.0), one.color, 0.4) * exp(-one.age * 11.0) * exp(-away * 5.0) * 3.2;
      sum += one.color * exp(-one.age * 1.7) * exp(-away * 2.4) * 0.09;
      if (away > 1.35) continue;

      float fade = exp(-one.age * (isWillow ? 0.55 : 0.75)) * smoothstep(life, life * 0.55, one.age);
      float3 gold = float3(1.0, 0.62, 0.24);
      float3 color = mix(float3(1.0, 0.94, 0.84), isWillow ? gold : one.color, smoothstep(0.03, 0.40, one.age));
      for (int k = 0; k < 7; k++) {
        float age = one.age - float(k) * (isWillow ? 0.070 : 0.036) * (1.0 + one.age * 0.6);
        if (age < 0.02) break;
        float radius = one.reach * (1.0 - exp(-age * 2.7));
        float3 center = to - float3(0, one.reach * (isWillow ? 0.13 : 0.085) * age * age, 0);
        float middle = dot(center, ray);
        float inner = radius * radius - dot(center, center) + middle * middle;
        // Just past the ball's edge there can still be half a star.
        if (inner < -radius * radius * 0.10) continue;
        float chord = sqrt(max(inner, 0.0));
        for (int side = -1; side <= 1; side += 2) {
          float3 q = (ray * (middle + float(side) * chord) - center) / radius;
          float rows = 10.0;
          float row = clamp(floor(acos(clamp(q.y, -1.0, 1.0)) / 3.14159 * rows), 0.0, rows - 1.0);
          float count = max(3.0, floor(sin((row + 0.5) / rows * 3.14159) * rows * 1.9));
          float column = floor((atan2(q.z, q.x) / 6.28318 + 0.5) * count);
          column = column >= count ? 0.0 : column;
          float seed = hash(float2(row * 17.0 + column, one.seed * 90.0));
          float other = hash(float2(seed * 71.0, row + 2.0));
          float polar = (row + 0.5 + 0.55 * (seed - 0.5)) / rows * 3.14159;
          float around = ((column + 0.5 + 0.55 * (other - 0.5)) / count - 0.5) * 6.28318;
          float3 star = center + radius * (0.90 + 0.14 * other) * float3(sin(polar) * cos(around), cos(polar), sin(polar) * sin(around));
          float d = length(star - ray * dot(star, ray));
          float size = max(pixel * 1.1, one.reach * 0.016) * (k == 0 ? 1.0 : 0.75);
          // At the end they flicker out, each at its own time.
          float alive = smoothstep(0.0, 0.25, life * (0.62 + 0.38 * seed) - one.age);
          float flicker = one.age > life * 0.42 ? 0.35 + 0.95 * step(0.45, fract(seed * 13.0 + u.time * (5.0 + 6.0 * other))) : 1.0;
          float tail = k == 0 ? 1.5 : 0.62 * pow(1.0 - float(k) / 7.0, 1.6);
          sum += color * exp(-d * d / (size * size)) * fade * alive * flicker * tail * 1.5;
        }
      }
    }
    return sum;
  }

  // MARK: The room

  /// The dark room behind the globe, out of focus.
  static float3 night(float2 p, float time) {
    float3 color = mix(float3(0.0045, 0.0050, 0.0075), float3(0.020, 0.019, 0.024), exp(-dot(p - float2(0.3, 0.4), p - float2(0.3, 0.4)) * 0.28));
    for (int layer = 0; layer < 3; layer++) {
      float scale = 1.05 + 0.75 * float(layer);
      float2 grid = p * scale + float2(float(layer) * 3.7, 11.3);
      float2 cell = floor(grid);
      for (int neighbour = 0; neighbour < 2; neighbour++) {
        float2 c = cell + float2(neighbour, 0);
        float seed = hash(c + float(layer) * 9.0);
        float2 center = 0.5 + 0.55 * (float2(hash(c + 3.1), hash(c + 8.7)) - 0.5) + c - cell;
        float size = (0.16 + 0.10 * hash(c + 5.5));
        float d = length(fract(grid) - center) / size;
        float shape = smoothstep(1.0, 0.90, d) * (0.62 + 0.38 * smoothstep(0.55, 0.95, d));
        float3 tint = seed > 0.86 ? float3(0.80, 0.14, 0.07) : seed > 0.30 ? float3(1.0, 0.52, 0.18) : float3(0.35, 0.50, 0.85);
        float calm = smoothstep(1.85, 1.0, abs(p.y - 0.25));
        color += tint * shape * step(0.52, fract(seed * 7.3)) * 0.075 * calm * (0.75 + 0.25 * sin(time * 0.5 + seed * 30.0));
      }
    }
    return color;
  }

  /// What shiny things reflect: a tall window to the upper left, a warm lamp to the right.
  static float3 room(float3 ray, float blur) {
    float3 color = mix(float3(0.020, 0.013, 0.009), float3(0.050, 0.052, 0.062), smoothstep(-0.35, 0.7, ray.y));
    float3 across = normalize(float3(0.72, 0.0, 0.69));
    float ahead = dot(ray, normalize(float3(-0.62, 0.42, 0.66)));
    float2 q = float2(dot(ray, across), ray.y - 0.45) / max(ahead, 0.2);
    float2 pane = abs(q) - float2(0.24, 0.36);
    float bars = min(abs(q.x), min(abs(q.y - 0.12), abs(q.y + 0.12)));
    float window = smoothstep(blur, -blur, max(pane.x, pane.y)) * mix(1.0, smoothstep(0.004, 0.020 + blur * 0.4, bars), saturate(1.2 - blur * 4.0));
    color += float3(0.72, 0.86, 1.10) * 2.3 * window * smoothstep(0.1, 0.4, ahead);
    float lamp = saturate(dot(ray, normalize(float3(0.80, 0.22, 0.42))));
    color += float3(1.0, 0.56, 0.24) * (2.6 * pow(lamp, 90.0 / (1.0 + blur * 14.0)) + 0.10 * pow(lamp, 4.0));
    return color;
  }

  // MARK: The base

  /// Distance and what was hit: 0 wood, 1 brass. The key's direction, or zero to leave the key out.
  static float2 musicBox(float3 p, float2 key) {
    float radius = length(p.xz);
    // Turned on a lathe: a body with a waist, a bead and a step.
    float y = p.y + 1.01;
    float body = 0.835 - 0.10 * y + 0.055 * y * y * 8.0;
    float wood = max(radius - body, abs(y) - 0.235);
    wood = smoothMin(wood, length(float2(radius - 0.880, y + 0.165)) - 0.030, 0.018);
    float2 hit = float2(wood * 0.80, 0.0);
    float brass = disc(p - float3(0, baseTop - 0.100, 0), 0.858, 0.092, 0.010);
    brass = min(brass, length(float2(radius - 0.842, p.y - baseTop + 0.004)) - 0.022);
    brass = min(brass, length(float2(radius - 0.856, p.y - baseTop + 0.180)) - 0.017);
    float foot = disc(p - float3(0, -1.290, 0), 0.950, 0.070, 0.020);
    foot = smoothMin(foot, disc(p - float3(0, -1.215, 0), 0.905, 0.018, 0.012), 0.012);
    hit = foot * 0.95 < hit.x ? float2(foot * 0.95, 0.0) : hit;
    // The winding key, on the front: two wings on a barrel, which turns in a rosette.
    float3 k = p - float3(0, -0.98, 0.835);
    float near = dot(key, key) > 0.0 ? length(k - float3(0, 0, 0.06)) - 0.27 : 1.0;
    if (near > 0.03) {
      // Far from it a ray must still not step past it.
      brass = min(brass, near);
    } else {
      brass = min(brass, disc(k.xzy, 0.066, 0.016, 0.008));
      brass = min(brass, disc(k.xzy, 0.050, 0.026, 0.008));
      k.xy = rotate(k.xy, key);
      float barrel = disc(k.xzy - float3(0, 0.075, 0), 0.027, 0.062, 0.006);
      k.z -= 0.112;
      float across = abs(k.x) - 0.112;
      float ring = abs(length(float2(across, k.y * 1.10)) - 0.066);
      // Flat, with rounded edges, and thicker towards the barrel.
      float wing = length(max(float2(ring - 0.014, abs(k.z) - 0.008), 0.0)) - 0.009;
      float bridge = box(float3(k.x, k.y, k.z), float3(0.040, 0.013, 0.007)) - 0.010;
      brass = min(brass, smoothMin(smoothMin(wing, bridge, 0.022), barrel, 0.018) * 0.85);
    }
    return brass < hit.x ? float2(brass, 1.0) : hit;
  }

  static float3 musicBoxNormal(float3 p, float2 key) {
    float2 e = float2(0.0018, -0.0018);
    return normalize(e.xyy * musicBox(p + e.xyy, key).x + e.yyx * musicBox(p + e.yyx, key).x +
                     e.yxy * musicBox(p + e.yxy, key).x + e.xxx * musicBox(p + e.xxx, key).x);
  }

  static float musicBoxShade(float3 p, float3 n, float2 key) {
    float open = 1.0;
    for (int i = 1; i <= 4; i++) {
      float reach = 0.035 * float(i);
      open -= max(0.0, reach - musicBox(p + n * reach, key).x) * 5.5 / float(i * i);
    }
    return saturate(open) * smoothstep(-0.02, 0.22, p.y - tableY + 0.03);
  }

  static float3 walnut(float3 p, float scale) {
    // The rings of a trunk, cut lengthways.
    float3 q = p * scale;
    q.xy += 0.16 * (float2(fbm(q * float3(1.6, 1.6, 0.7)), fbm(q * float3(1.6, 1.6, 0.7) + 5.0)) - 0.5);
    float rings = length(q.xy * float2(1.0, 0.8) + float2(0.35, 1.25)) * 17.0;
    float ring = fract(rings);
    ring = smoothstep(0.0, 0.8, ring) * smoothstep(1.0, 0.80, ring);
    float fibre = noise(float3(q.x * 55.0, q.y * 55.0, q.z * 2.5));
    float pores = noise(float3(q.x * 170.0, q.y * 170.0, q.z * 9.0));
    float3 color = mix(float3(0.034, 0.014, 0.008), float3(0.120, 0.052, 0.024), 0.20 + 0.45 * ring + 0.45 * fibre);
    return color * (0.70 + 0.34 * smoothstep(0.20, 0.55, pores));
  }

  static float3 shadeMusicBox(float3 p, float3 ray, float material, float2 key, constant Uniforms &u) {
    float3 n = musicBoxNormal(p, key);
    float shade = musicBoxShade(p, n, key);
    float underGlass = exp(-max(0.0, baseTop - p.y) * 9.0);
    float3 glow = warmLight * underGlass * (0.10 + 0.28 * u.glow) + u.flash.rgb * underGlass * 0.6;
    if (material == 1.0) {
      // Brushed around the axis, with fingerprints.
      float brushed = noise(float3(p.y * 420.0, length(p.xz) * 420.0, 1.0)) - 0.5;
      float stain = fbm(p * 9.0);
      float3 m = normalize(n + float3(0, brushed * 0.10, 0));
      float3 mirrored = reflect(ray, m);
      float3 around = room(mirrored, 0.08 + 0.18 * stain) + glow * 0.35;
      around += 0.035 + 0.09 * saturate(m.y) + 0.10 * saturate(dot(m, normalize(moon)));
      float3 brass = mix(float3(0.88, 0.66, 0.36), float3(0.62, 0.42, 0.20), stain);
      return mix(brass, float3(1.0), 0.6 * fresnel(-dot(m, ray), 0.0)) * around * shade * 1.15;
    }
    float3 wood = walnut(p.yzx, 1.0);
    float3 window = normalize(moon);
    float open = 1.0;
    float beside = length(p - float3(0.03, -1.03, 0.85));
    if (beside < 0.36) {
      // The key's shadow, fading out before its edge.
      float t = 0.030;
      for (int step = 0; step < 14 && t < 0.34; step++) {
        float clear = musicBox(p + window * t, key).x;
        open = min(open, saturate(0.5 + clear * 9.0 / t * 0.5));
        t += clamp(clear, 0.010, 0.040);
      }
      open = mix(open, 1.0, smoothstep(0.24, 0.36, beside));
    }
    float3 light = float3(0.70, 0.84, 1.05) * 1.35 * open * saturate(dot(n, window)) + float3(1.0, 0.60, 0.30) * 0.75 * saturate(dot(n, normalize(float3(0.80, 0.25, 0.42))));
    light += float3(0.11, 0.09, 0.08) * (0.7 + 0.3 * n.y) + glow * 1.6;
    float3 color = wood * light * shade;
    // Varnish.
    return color + room(reflect(ray, n), 0.07) * fresnel(-dot(n, ray), 0.045) * mix(0.35, 1.0, shade);
  }

  /// Marches the base. Returns the distance and the material, or a negative material for a miss.
  static float2 hitMusicBox(float3 origin, float3 ray, float2 key, int steps) {
    float2 bounds = hitSphere(origin - float3(0, -1.03, 0.1), ray, 1.12);
    if (bounds.x > bounds.y || bounds.y < 0.0) return float2(0.0, -1.0);
    float t = max(bounds.x, 0.0);
    for (int step = 0; step < steps && t < bounds.y; step++) {
      float2 hit = musicBox(origin + ray * t, key);
      if (hit.x < 0.0016) return float2(t, hit.y);
      t += hit.x;
    }
    return float2(0.0, -1.0);
  }

  static float3 table(float3 p, float3 ray, constant Uniforms &u) {
    float radius = length(p.xz);
    float plank = floor(p.z * 1.55 + 0.35);
    float seam = abs(fract(p.z * 1.55 + 0.35) - 0.5);
    float3 wood = walnut(float3(p.z * 0.9 + plank * 3.1, plank * 1.7, p.x + plank * 5.0), 0.75) * 0.62;
    wood *= 0.25 + 0.75 * smoothstep(0.500, 0.488, seam);
    // The window lights the table, the globe shades it, and glows on it through the glass.
    float2 away = p.xz - float2(0.42, -0.40);
    float shadow = smoothstep(0.55, 1.75, length(away)) * smoothstep(0.86, 1.22, radius);
    float3 light = float3(0.60, 0.74, 0.95) * 0.62 * mix(0.12, 1.0, shadow) * exp(-dot(p.xz, p.xz) * 0.05);
    light += float3(1.0, 0.58, 0.28) * 0.20 * exp(-length(p.xz - float2(2.2, 0.8)) * 0.8);
    light += warmLight * exp(-max(0.0, radius - 0.93) * 3.2) * smoothstep(0.93, 1.10, radius) * (0.10 + 0.22 * u.glow);
    light += u.flash.rgb * exp(-max(0.0, radius - 0.93) * 1.3) * 0.55;
    float2 focus = p.xz - float2(1.02, -0.62);
    light += float3(0.70, 0.86, 1.05) * 0.40 * exp(-dot(focus, focus) * 9.0);
    float3 color = wood * light;

    float3 n = normalize(float3(0.012 * (noise(p * 24.0) - 0.5), 1.0, 0.012 * (noise(p * 24.0 + 9.0) - 0.5)));
    float3 mirrored = reflect(ray, n);
    float3 reflected = room(mirrored, 0.16) * 0.6;
    if (radius < 1.9) {
      // Too thin to reflect cleanly, so the key is left out.
      float2 hit = hitMusicBox(p, mirrored, 0.0, 26);
      if (hit.y >= 0.0) reflected = mix(reflected, shadeMusicBox(p + mirrored * hit.x, mirrored, hit.y, 0.0, u), exp(-hit.x * 1.6));
    }
    return color + reflected * fresnel(-dot(n, ray), 0.05) * 0.85;
  }

  // MARK: The picture

  /// Everything seen through the glass, along a ray that is already bent by it.
  static float3 inside(float3 origin, float3 ray, float pixelSlope, float before, Village village, constant Uniforms &u) {
    float end = hitSphere(origin, ray, 0.985 + 0.75 * u.vista).y;
    float2 turn = turned(u.turn);
    float3 villageOrigin = origin;
    float3 villageRay = ray;
    float3 light = normalize(moon);
    villageOrigin.xz = rotate(origin.xz, turn);
    villageRay.xz = rotate(ray.xz, turn);
    light.xz = rotate(light.xz, turn);

    float3 shine = 0.0;
    float3 local = toBuilding(villageOrigin, roomHouse);
    if (u.indoors > 0.5) {
      float3 localRay = villageRay;
      localRay.xz = rotate(localRay.xz, buildingTurns[roomHouse]);
      float left;
      float3 color = roomView(local, localRay, pixelSlope, before, light, false, village, u, left);
      if (left < 0.0) return color;
      // Out through the door, into the village.
      shine = color;
      left += 0.004;
      origin += ray * left;
      villageOrigin += villageRay * left;
      end -= left;
      before += left;
    }

    // Below the snow there is only the base, so a ray that starts there has hit the snow already.
    float t = 0.0;
    float2 hit = float2(1.0, -1.0);
    bool found = false;
    int steps = u.inside > 0.5 ? 110 : 76;
    // Nothing stands above the textures.
    float top = villageRay.y > 0.0 ? min(end, (0.545 - villageOrigin.y) / villageRay.y) : end;
    bool4 passes = bool4(passesBy(villageOrigin, villageRay, carollersPlace, 0.150), passesBy(villageOrigin, villageRay, starPosition, 0.080),
                         passesBy(villageOrigin, villageRay, navePlace, 0.290), passesBy(villageOrigin, villageRay, belfryPlace, 0.065));
    for (int step = 0; step < steps && t < top; step++) {
      hit = scene(villageOrigin + villageRay * t, passes, village, u);
      if (hit.x < 0.0010 + 0.4 * pixelSlope * (before + t)) {
        found = true;
        break;
      }
      t += hit.x;
    }

    float3 color;
    if (found) {
      color = shadeVillage(villageOrigin + villageRay * t, villageRay, hit.y, pixelSlope * (before + t), before + t, light, village, u);
      t = max(t, 0.0);
    } else {
      t = end;
      float3 far = origin + ray * end;
      // The room again, upside down through the water.
      float3 out = refract(ray, -normalize(far), 1.25);
      if (dot(out, out) < 0.5) out = reflect(ray, -normalize(far));
      float3 behind = out.z < -0.05 && out.y > -0.42 ? night(out.xy / -out.z * 3.2, u.time) * 1.1 : float3(0.012, 0.009, 0.008);
      behind += float3(0.010, 0.016, 0.028);
      // From inside the village, a night sky.
      float3 sky = mix(float3(0.030, 0.042, 0.078), float3(0.004, 0.007, 0.020), smoothstep(-0.05, 0.75, ray.y));
      float3 cell = floor(ray * 60.0);
      float seed = hash(cell.xy + cell.z * 7.3);
      sky += float3(0.8, 0.9, 1.0) * step(0.965, seed) * smoothstep(0.16, 0.0, length(fract(ray * 60.0) - 0.5)) * (0.5 + 0.5 * seed) * smoothstep(0.0, 0.3, ray.y);
      color = mix(behind, sky, u.inside);
      color += fireworks(origin, ray, pixelSlope, u) + u.flash.rgb * 0.035;
    }

    // The water is a little cloudy, and light hangs in it around the star and the windows.
    color = mix(color, float3(0.030, 0.042, 0.068), 1.0 - exp(-t * 0.16));
    float3 to = starPosition - villageOrigin;
    float along = clamp(dot(to, villageRay), 0.0, t + 0.06);
    float away = length(to - villageRay * along);
    color += float3(1.0, 0.62, 0.26) * (exp(-away * 34.0) * 0.50 + exp(-away * 8.0) * 0.055) * (1.0 + 0.9 * u.glow);
    float4 levels = houseLevels(u);
    for (int i = 0; i < 4; i++) {
      to = float3(buildings[i].x, groundY + 0.10, buildings[i].y) - villageOrigin;
      along = clamp(dot(to, villageRay), 0.0, t + 0.10);
      away = length(to - villageRay * along);
      color += warmLight * exp(-away * 9.0) * (0.012 + levels[i] * 0.16);
    }

    // A shake lifts a white cloud from the ground.
    float haze = u.swirl * u.swirl * (0.05 + 0.26 * smoothstep(0.7, -0.5, origin.y + ray.y * t * 0.5));
    color = mix(color, float3(0.30, 0.36, 0.46), haze * saturate(t * 0.9));
    if (u.dust < 11.0) color = avalanche(color, villageOrigin, villageRay, t, u);
    float flakes = min(snowfall(origin, ray, float2(0.0, t), pixelSlope, u), 1.3);
    color = mix(color, float3(0.66, 0.74, 0.86) * (1.0 + 0.35 * u.glow) + u.flash.rgb * 0.35, flakes * 0.85);
    return color + shine;
  }

  /// The response of film: it rolls off highlights instead of clipping them (Narkowicz's ACES fit).
  static float3 develop(float3 x) {
    return saturate(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14));
  }

  /// The lens darkens the corners, then the film is developed.
  static float4 finished(float3 color, float2 p, float2 pixel, float time) {
    color *= 1.0 - 0.055 * dot(p, p);
    color = pow(develop(color * 1.25), 1.0 / 2.2);
    // Grain, which also dithers away the banding that dark gradients show in compressed video.
    color += (hash(pixel + fract(time) * 61.0) - 0.5) * 0.020;
    return float4(color, 1.0);
  }

  fragment float4 snowGlobeFragment(float4 position [[position]], constant Uniforms &u [[buffer(0)]], Village village) {
    // Wide screens fit the globe's height instead of its width.
    float unit = min(u.size.x * 0.5, u.size.y * 0.27);
    float2 p = (position.xy - 0.5 * u.size) / unit;
    p.y = -p.y;

    // Closing in by the same factor every moment looks steady all the way to the village. Inside,
    // the camera stands at the foot of the glass, looking over the village.
    float in = u.inside;
    if (in >= 1.0) {
      float slope = 0.56;
      float3 ray = normalize(float3(u.gaze.x, 0, u.gaze.y) * p.x * slope + float3(0, p.y * slope + u.eye.w, 0) + float3(u.gaze.y, 0, -u.gaze.x));
      return finished(inside(u.eye.xyz, ray, slope / unit, 0.0, village, u), p, position.xy, u.time);
    }
    float wide = smoothstep(0.35, 1.0, in);
    float2 yaw = turned(u.tilt.x + u.orbit);
    float2 pitch = turned((0.15 + u.tilt.y) * (1.0 - in));
    float slope = mix(0.1773, 0.56, wide);
    float3 origin = float3(0, 0, 6.6 * pow(length(u.eye.xz) / 6.6, in));
    float3 ray = normalize(float3(p.x * slope, p.y * slope + mix(-0.0182, 0.20 + u.tilt.y, wide), -1.0));
    origin.yz = rotate(origin.yz, float2(pitch.x, -pitch.y));
    ray.yz = rotate(ray.yz, float2(pitch.x, -pitch.y));
    origin.y += insideHeight * in;
    // The camera walks around the globe, but the room and the base stay behind it.
    float2 walk = yaw;
    float pixelSlope = slope / unit;
    float2 key = turned(u.keyAngle);

    float3 color = night(p + 0.6 * u.tilt, u.time);
    float depth = 1e3;
    if (ray.y < 0.0) {
      depth = (tableY - origin.y) / ray.y;
      float3 surface = origin + ray * depth;
      float shown = smoothstep(-6.5, -1.5, surface.z);
      if (shown > 0.0 && in < 0.95) color = mix(color, table(surface, ray, u), shown);
    }

    float2 base = in < 0.95 ? hitMusicBox(origin, ray, key, 56) : float2(0.0, -1.0);
    if (base.y >= 0.0) {
      depth = base.x;
      color = shadeMusicBox(origin + ray * depth, ray, base.y, key, u);
    }

    float2 glass = hitSphere(origin, ray, 1.0);
    float distance = length(origin);
    if (distance < 1.0) {
      // On the way in, before the camera arrives.
      float3 from = origin;
      float3 to = ray;
      from.xz = rotate(from.xz, walk);
      to.xz = rotate(to.xz, walk);
      color = inside(from, to, pixelSlope, 0.0, village, u);
    } else if (glass.x < glass.y && glass.x < depth) {
      float3 surface = origin + ray * glass.x;
      float3 n = surface;
      float facing = saturate(-dot(n, ray));
      float shiny = 1.0 - wide;
      // Below its rim the globe sits in the base.
      if (surface.y > baseTop) {
        float3 from = surface * 0.985;
        float3 to = refract(ray, n, mix(0.80, 1.0, wide));
        from.xz = rotate(from.xz, walk);
        to.xz = rotate(to.xz, walk);
        color = inside(from, to, pixelSlope * mix(0.85, 1.0, wide), glass.x, village, u);
        // The wall of the glass is thick to look through at the rim.
        color *= mix(1.0, 0.35 + 0.65 * smoothstep(0.02, 0.34, facing), shiny);
      }
      float3 mirrored = reflect(ray, n);
      color += room(mirrored, 0.022) * fresnel(facing, 0.045) * shiny;
      // The far wall reflects the window once more, upside down and faintly.
      float3 back = reflect(normalize(ray + n * 0.9 * facing), -n);
      color += room(float3(-back.x, -back.y, back.z), 0.09) * 0.020 * smoothstep(0.1, 0.5, facing) * shiny;
      color += (float3(0.45, 0.60, 0.85) * 0.16 + u.flash.rgb * 0.30) * pow(1.0 - facing, 6.0) * shiny;
    }
    return finished(color, p, position.xy, u.time);
  }
  """
