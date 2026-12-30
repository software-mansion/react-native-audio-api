/// The room behind the red house's door: its geometry, the kernels that compute it once into 3D
/// textures like the village, and how it is drawn. It is as large as the house, in the house's own
/// coordinates: the floor is y = 0, the door is at +z and the fireplace at -z.
let roomShaderSource = """

  constant int roomHouse = 1;
  constant float roomX = 0.124;
  constant float roomZ = 0.148;
  constant float3 roomMin = float3(-0.13, -0.006, -0.158);
  constant float3 roomSize = float3(0.26, 0.302, 0.316);
  constant float2 doorSize = float2(0.020, 0.043);

  constant float floorId = 30.0;
  constant float plankId = 31.0;
  constant float beamId = 32.0;
  constant float stoneId = 33.0;
  constant float fabricId = 34.0;
  constant float rugId = 35.0;
  constant float leafId = 36.0;
  constant float needleId = 37.0;
  constant float metalId = 38.0;
  constant float booksId = 39.0;
  constant float waxId = 41.0;
  constant float stockingId = 42.0;
  constant float logId = 43.0;
  constant float presentId = 44.0;
  constant float catId = 45.0;

  static float3 toRoom(float3 p) { return (p - roomMin) / roomSize; }

  static float roomAt(texture3d<float> room, float3 p) { return room.sample(volumeSampler, toRoom(p)).x; }

  static float rounded(float3 p, float3 size, float radius) { return box(p, size - radius) - radius; }

  static float limb(float3 p, float3 a, float3 b, float radius) {
    float3 pa = p - a;
    float3 ba = b - a;
    return length(pa - ba * saturate(dot(pa, ba) / dot(ba, ba))) - radius;
  }

  static float2 nearer(float2 a, float2 b) { return b.x < a.x ? b : a; }

  constant float3 roomTree = float3(-0.078, 0.0, -0.084);
  constant float roomTreeHeight = 0.135;

  static float roomWalls(float3 p) {
    float steep = 0.66;
    float flat = sqrt(1.0 - steep * steep);
    float ridge = 0.17 + 0.13 * 1.2 * steep / flat;
    float side = roomX - abs(p.x);
    float roof = -(abs(p.x) * steep + (p.y - ridge) * flat) - 0.012;
    float back = p.z + roomZ;
    float front = max(roomZ - p.z, -box(p.xy - float2(0, doorSize.y - 0.002), doorSize));
    return min(min(side, roof), min(back, front));
  }

  /// Everything that stands still, distance and id.
  static float2 roomMap(float3 p) {
    float2 hit = nearer(float2(p.y, floorId), float2(roomWalls(p), plankId));

    // Beams under the roof, and the door's frame.
    float3 q = p;
    q.z = abs(abs(q.z) - 0.045) - 0.045;
    hit = nearer(hit, float2(rounded(float3(p.x, p.y - 0.168, q.z), float3(roomX, 0.0065, 0.0055), 0.001), beamId));
    float frame = max(box(float3(p.x, p.y - 0.043, p.z - roomZ), float3(0.0255, 0.0485, 0.003)), -box(p.xy - float2(0, 0.041), doorSize));
    hit = nearer(hit, float2(frame, beamId));

    // The fireplace.
    float3 f = p - float3(0, 0, -roomZ);
    if (f.z < 0.08) {
      float breast = box(f - float3(0, 0.12, 0.012), float3(0.046, 0.20, 0.016));
      float2 mouth = float2(abs(f.x), f.y);
      float opening = max(min(box(mouth, float2(0.025, 0.030)), length((mouth - float2(0, 0.030)) * float2(1.0, 1.6)) - 0.025), abs(f.z - 0.018) - 0.024);
      breast = max(breast, -opening);
      breast -= 0.0016 * smoothstep(0.35, 0.75, fbm(float3(f.x * 60.0, f.y * 95.0, f.z * 60.0)));
      hit = nearer(hit, float2(breast * 0.8, stoneId));
      hit = nearer(hit, float2(rounded(f - float3(0, 0.002, 0.044), float3(0.052, 0.003, 0.018), 0.001), stoneId));
      hit = nearer(hit, float2(rounded(f - float3(0, 0.069, 0.020), float3(0.056, 0.0036, 0.021), 0.001), beamId));
      float logs = limb(f, float3(-0.017, 0.0065, 0.017), float3(0.016, 0.0065, 0.021), 0.0048);
      logs = min(logs, limb(f, float3(-0.013, 0.0065, 0.028), float3(0.018, 0.0060, 0.026), 0.0042));
      logs = min(logs, limb(f, float3(-0.012, 0.0140, 0.024), float3(0.012, 0.0155, 0.020), 0.0040));
      logs -= 0.0007 * noise(f * 500.0);
      hit = nearer(hit, float2(logs * 0.8, logId));
      // Stockings, a garland and a wreath.
      float3 s = f - float3(0, 0.0, 0.0425);
      s.x -= 0.024 * clamp(round(s.x / 0.024), -1.0, 1.0);
      float stocking = limb(s, float3(0, 0.060, 0), float3(0, 0.046, 0), 0.0050);
      stocking = smoothMin(stocking, limb(s, float3(0, 0.044, 0), float3(0.0065, 0.0415, 0.001), 0.0045), 0.004);
      hit = nearer(hit, float2(stocking * 0.9, stockingId));
      float hang = 0.0726 - 0.005 * abs(sin(f.x * 85.0));
      float garland = length(float2(f.y - hang, f.z - 0.0395)) - 0.0052 - 0.004 * (noise(f * 420.0) - 0.5);
      garland = max(garland, abs(f.x) - 0.057);
      float wreath = length(float2(length(f.xy - float2(0, 0.112)) - 0.0165, f.z - 0.031)) - 0.0050 - 0.004 * (noise(f * 420.0) - 0.5);
      hit = nearer(hit, float2(min(garland, wreath) * 0.7, needleId));
      float bow = min(length((f - float3(-0.004, 0.097, 0.036)) * float3(0.8, 1.2, 1)), length((f - float3(0.004, 0.097, 0.036)) * float3(0.8, 1.2, 1))) - 0.0036;
      hit = nearer(hit, float2(bow * 0.8, stockingId));
      // Candles on the shelf.
      float3 c = f - float3(0, 0.0726, 0.012);
      c.x = abs(c.x) - 0.040;
      float candle = max(length(c.xz) - 0.0030, abs(c.y - 0.008) - 0.010);
      hit = nearer(hit, float2(candle, waxId));
    }

    // The tree, with presents.
    float3 t = p - roomTree;
    float tree = fir(t - float3(0, 0.010, 0), roomTreeHeight, 9.0, 3.0);
    hit = nearer(hit, float2(tree, needleId));
    float up = saturate((t.y - 0.010) / roomTreeHeight);
    float turn = atan2(t.z, t.x) / 6.28318 + 0.5;
    float row = clamp(floor(up * 6.0), 0.0, 4.0);
    float reach = firRadius((row + 0.5) / 6.0, roomTreeHeight) * 0.92;
    float count = 9.0 - row * 1.4;
    count = floor(count);
    float angle = ((floor(turn * count + 0.4 * row) + 0.5 - 0.4 * row) / count - 0.5) * 6.28318;
    float ball = length(t - float3(cos(angle) * reach, 0.007 + (row + 0.5) / 6.0 * roomTreeHeight, sin(angle) * reach)) - 0.0036;
    hit = nearer(hit, float2(ball * 0.7, metalId));
    float gifts = rounded(p - float3(-0.060, 0.0085, -0.040), float3(0.011, 0.0085, 0.009), 0.0006);
    gifts = min(gifts, rounded(p - float3(-0.088, 0.0060, -0.036), float3(0.009, 0.0060, 0.012), 0.0006));
    gifts = min(gifts, rounded(p - float3(-0.061, 0.0225, -0.041), float3(0.007, 0.0055, 0.006), 0.0006));
    hit = nearer(hit, float2(gifts, presentId));

    // An armchair turned to the fire, and a table with a mug.
    float3 a = p - float3(0.068, 0, -0.066);
    if (length(a - float3(0, 0.03, 0)) < 0.085) {
      a.xz = rotate(a.xz, float2(0.62, 0.785));
      float chair = rounded(a - float3(0, 0.016, 0), float3(0.024, 0.009, 0.022), 0.004);
      chair = smoothMin(chair, rounded(a - float3(0, 0.036, 0.021 + 0.16 * (a.y - 0.03)), float3(0.024, 0.030, 0.0055), 0.005), 0.004);
      chair = smoothMin(chair, rounded(float3(abs(a.x) - 0.024, a.y - 0.024, a.z - 0.002), float3(0.0050, 0.014, 0.021), 0.0045), 0.003);
      hit = nearer(hit, float2(chair * 0.9, fabricId));
      float legs = rounded(float3(abs(a.x) - 0.022, a.y - 0.004, abs(a.z) - 0.018), float3(0.0018, 0.004, 0.0018), 0.0004);
      hit = nearer(hit, float2(legs, beamId));
    } else {
      hit.x = min(hit.x, length(a - float3(0, 0.03, 0)) - 0.080);
    }
    float3 b = p - float3(0.099, 0, -0.012);
    float table = max(length(b.xz) - 0.0165, abs(b.y - 0.034) - 0.0014);
    table = min(table, max(length(b.xz) - 0.0024, abs(b.y - 0.017) - 0.017));
    table = min(table, max(length(b.xz) - 0.010 + b.y, abs(b.y - 0.001) - 0.0015));
    hit = nearer(hit, float2(table * 0.9, beamId));
    float3 m = b - float3(-0.004, 0.0395, 0.003);
    float mug = max(max(length(m.xz) - 0.0040, abs(m.y) - 0.0042), -max(length(m.xz) - 0.0034, -m.y - 0.002));
    mug = min(mug, max(length(float2(length(m.xy - float2(0.0045, 0)) - 0.0022, m.z)) - 0.0007, -m.x + 0.003));
    hit = nearer(hit, float2(mug, waxId));

    // Books along the left wall.
    float3 k = p - float3(-roomX + 0.009, 0.0, 0.052);
    float shelf = box(k - float3(0, 0.056, 0), float3(0.0095, 0.056, 0.036));
    if (shelf < 0.01) {
      float level = clamp(round((k.y - 0.0135) / 0.0215), 0.0, 4.0) * 0.0215 + 0.0135;
      float room = box(float3(k.x - 0.004, k.y - level - 0.0006, k.z), float3(0.0100, 0.0095, 0.0340));
      hit = nearer(hit, float2(max(shelf, -room), beamId));
      float cell = floor(k.z / 0.0036);
      float tall = 0.0130 + 0.0050 * hash(float2(cell, level * 90.0));
      float book = box(float3(k.x + 0.0015, k.y - level + 0.0090 - tall * 0.5, k.z - (cell + 0.5) * 0.0036), float3(0.0066, tall * 0.5, 0.0016));
      hit = nearer(hit, float2(max(book, abs(k.z) - 0.033) * 0.7, booksId));
    } else {
      hit.x = min(hit.x, shelf);
    }

    float3 r = (p - float3(0.004, 0, -0.060)) * float3(1.0, 1.0, 1.45);
    float rug = max(length(r.xz) - 0.056, p.y - 0.0016);
    return nearer(hit, float2(rug * 0.65, rugId));
  }

  constant float3 catPlace = float3(-0.004, 0.0016, -0.052);

  /// A cat on the rug, warming its back at the fire and looking at whoever comes in.
  static float cat(float3 p, float time) {
    p -= catPlace;
    float bound = length(p - float3(0, 0.008, 0)) - 0.024;
    if (bound > 0.006) return bound;
    float breath = 1.0 + 0.03 * sin(time * 1.7);
    float3 q = p - float3(-0.002, 0.0062, -0.002);
    float body = (length(q / float3(0.0140, 0.0068 * breath, 0.0078)) - 1.0) * 0.0062;
    body = smoothMin(body, length((p - float3(-0.0095, 0.0055, 0.0)) / float3(1.0, 1.0, 1.1)) - 0.0060, 0.004);
    float chest = limb(p, float3(0.0070, 0.0060, 0.0025), float3(0.0092, 0.0125, 0.0045), 0.0042);
    body = smoothMin(body, chest, 0.004);
    float3 h = p - float3(0.0098, 0.0162, 0.0062);
    h.xz = rotate(h.xz, turned(0.12 * sin(time * 0.6)));
    float head = (length(h / float3(0.0058, 0.0049, 0.0050)) - 1.0) * 0.0049;
    head = smoothMin(head, length(h - float3(0, -0.0015, 0.0040)) - 0.0021, 0.0015);
    float3 e = float3(abs(h.x) - 0.0036, h.y - 0.0036, h.z);
    e.xy = rotate(e.xy, turned(0.25));
    float ear = max(max(abs(e.x) * 0.86 + e.y * 0.5 - 0.0019, abs(e.z) - 0.0009 + e.y * 0.15), -e.y - 0.002);
    head = smoothMin(head, ear, 0.0008);
    float paws = limb(float3(abs(p.x - 0.0095) - 0.0027, p.yz), float3(0, 0.0022, 0.003), float3(0, 0.0017, 0.0115), 0.0018);
    float swing = 0.0016 * sin(time * 1.1);
    float tail = min(limb(p, float3(-0.0140, 0.0032, 0.001), float3(-0.0125, 0.0022, 0.0085), 0.0018),
                     limb(p, float3(-0.0125, 0.0022, 0.0085), float3(-0.0030, 0.0021 + abs(swing), 0.0112 + swing), 0.0017));
    return min(smoothMin(body, head, 0.0022), min(smoothMin(paws, body, 0.0015), smoothMin(tail, body, 0.0015))) * 0.75;
  }

  /// The door, on its hinge. It opens into the room.
  static float3 toLeaf(float3 p, float open) {
    float2 way = turned(open * 1.85);
    float2 h = p.xz - float2(-doorSize.x, roomZ + 0.004);
    return float3(dot(h, float2(way.x, -way.y)) - doorSize.x, p.y - doorSize.y + 0.002, dot(h, float2(way.y, way.x)));
  }

  static float leaf(float3 p, float open) {
    float3 q = toLeaf(p, open);
    float knob = length(q - float3(0.0145, -0.002, q.z > 0.0 ? 0.0034 : -0.0034)) - 0.0016;
    return min(box(q, float3(doorSize.x - 0.0004, doorSize.y - 0.0004, 0.0016)), knob);
  }

  kernel void bakeRoom(texture3d<float, access::write> room [[texture(0)]], uint3 id [[thread_position_in_grid]]) {
    float3 size = float3(room.get_width(), room.get_height(), room.get_depth());
    room.write(float4(roomMap(roomMin + (float3(id) + 0.5) / size * roomSize).x), id);
  }

  static float seenInRoom(texture3d<float> room, float3 p, float3 direction, float distance, float softness) {
    float open = 1.0;
    float t = 0.004;
    for (int step = 0; step < 16 && t < distance; step++) {
      float d = roomAt(room, p + direction * t);
      open = min(open, 0.5 + 0.5 * d * softness / t);
      if (open <= 0.0) return 0.0;
      t += max(abs(d), 0.004);
    }
    return smoothstep(0.0, 1.0, open);
  }

  /// How much light comes from everywhere, from the fire and from the tree.
  kernel void bakeRoomLight(texture3d<float> room [[texture(0)]], texture3d<float, access::write> light [[texture(1)]],
                            uint3 id [[thread_position_in_grid]]) {
    float3 size = float3(light.get_width(), light.get_height(), light.get_depth());
    float3 p = roomMin + (float3(id) + 0.5) / size * roomSize;
    float depth = roomAt(room, p);
    if (depth < 0.004) {
      float2 e = float2(0.004, -0.004);
      float3 out = e.xyy * roomAt(room, p + e.xyy) + e.yyx * roomAt(room, p + e.yyx) +
        e.yxy * roomAt(room, p + e.yxy) + e.xxx * roomAt(room, p + e.xxx);
      p += normalize(out + float3(0, 1e-6, 0)) * min(0.014, 0.005 - depth);
    }
    float open = 0.0;
    for (int i = 0; i < 26; i++) {
      float y = 1.0 - 2.0 * (float(i) + 0.5) / 26.0;
      float angle = float(i) * 2.39996;
      float flat = sqrt(1.0 - y * y);
      open += seenInRoom(room, p, float3(cos(angle) * flat, y, sin(angle) * flat), 0.055, 3.0);
    }
    float fire = 0.0;
    for (int i = 0; i < 8; i++) {
      float3 to = float3(0.016 * (float(i % 4) / 1.5 - 1.0), i < 4 ? 0.012 : 0.030, -roomZ + 0.034) - p;
      float distance = length(to);
      fire += seenInRoom(room, p, to / distance, distance - 0.006, 5.0) / (distance * distance + 0.0006);
    }
    float tree = 0.0;
    for (int i = 0; i < 9; i++) {
      float up = 0.1 + 0.8 * (float(i) + 0.5) / 9.0;
      float reach = firRadius(up, roomTreeHeight) + 0.006;
      float angle = float(i) * 2.39996;
      float3 to = roomTree + float3(cos(angle) * reach, 0.01 + up * roomTreeHeight, sin(angle) * reach) - p;
      float distance = length(to);
      tree += seenInRoom(room, p, to / distance, distance - 0.006, 5.0) / (distance * distance + 0.0004);
    }
    light.write(float4(open / 26.0, fire / 8.0, tree / 9.0, 0), id);
  }
  """
