internal import Metal

/// The village and the room, computed once by the kernels in `VillageShader.swift` and
/// `RoomShader.swift`.
struct VillageVolume {
  let shape: MTLTexture
  let ambient: MTLTexture
  let windows: MTLTexture
  let room: MTLTexture
  let roomLight: MTLTexture

  /// In the order of the shader's `Village`.
  var textures: [MTLTexture] { [shape, ambient, windows, room, roomLight] }

  /// The work is queued before any frame of the same queue, so the first one already sees it.
  init?(library: MTLLibrary, queue: MTLCommandQueue) {
    let device = queue.device
    func texture(_ format: MTLPixelFormat, _ size: MTLSize) -> MTLTexture? {
      let descriptor = MTLTextureDescriptor()
      descriptor.textureType = .type3D
      descriptor.pixelFormat = format
      descriptor.width = size.width
      descriptor.height = size.height
      descriptor.depth = size.depth
      descriptor.usage = [.shaderRead, .shaderWrite]
      descriptor.storageMode = .private
      return device.makeTexture(descriptor: descriptor)
    }
    func pipeline(_ name: String) -> MTLComputePipelineState? {
      library.makeFunction(name: name).flatMap { try? device.makeComputePipelineState(function: $0) }
    }
    let fine = MTLSize(width: 240, height: 140, depth: 240)
    let coarse = MTLSize(width: 120, height: 72, depth: 120)
    let roomFine = MTLSize(width: 144, height: 168, depth: 176)
    let roomCoarse = MTLSize(width: 48, height: 56, depth: 60)
    guard let shape = texture(.r16Float, fine),
      let ambient = texture(.rg16Float, coarse),
      let windows = texture(.rgba16Float, coarse),
      let room = texture(.r16Float, roomFine),
      let roomLight = texture(.rgba16Float, roomCoarse),
      let bakeShape = pipeline("bakeShape"),
      let bakeLight = pipeline("bakeLight"),
      let bakeRoom = pipeline("bakeRoom"),
      let bakeRoomLight = pipeline("bakeRoomLight"),
      let buffer = queue.makeCommandBuffer(),
      let encoder = buffer.makeComputeCommandEncoder()
    else { return nil }

    // Whole threadgroups: the simulator can't dispatch partial ones.
    let group = MTLSize(width: 4, height: 4, depth: 4)
    func dispatch(_ size: MTLSize) {
      encoder.dispatchThreadgroups(
        MTLSize(width: size.width / 4, height: size.height / 4, depth: size.depth / 4),
        threadsPerThreadgroup: group)
    }
    encoder.setComputePipelineState(bakeShape)
    encoder.setTexture(shape, index: 0)
    dispatch(fine)
    encoder.setComputePipelineState(bakeLight)
    encoder.setTexture(ambient, index: 1)
    encoder.setTexture(windows, index: 2)
    dispatch(coarse)
    encoder.setComputePipelineState(bakeRoom)
    encoder.setTexture(room, index: 0)
    dispatch(roomFine)
    encoder.setComputePipelineState(bakeRoomLight)
    encoder.setTexture(roomLight, index: 1)
    dispatch(roomCoarse)
    encoder.endEncoding()
    buffer.commit()

    self.shape = shape
    self.ambient = ambient
    self.windows = windows
    self.room = room
    self.roomLight = roomLight
  }
}
