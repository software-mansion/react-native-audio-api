internal import Metal

/// The compiled shaders and the computed village. They take a moment to make and never change, so
/// all globes share them.
final class SnowGlobeRenderer {
  static let pixelFormat = MTLPixelFormat.bgra8Unorm

  /// Made on first use, which waits for it. `HybridSnowGlobe` uses it in the background at launch,
  /// so that opening the globe doesn't. Nil where Metal can't run it.
  static let shared = SnowGlobeRenderer()

  let queue: MTLCommandQueue
  let pipeline: MTLRenderPipelineState
  let village: VillageVolume

  private init?() {
    guard let device = MTLCreateSystemDefaultDevice(),
      let queue = device.makeCommandQueue(),
      let library = try? device.makeLibrary(source: snowGlobeShaderSource, options: nil),
      let village = VillageVolume(library: library, queue: queue)
    else { return nil }

    let descriptor = MTLRenderPipelineDescriptor()
    descriptor.vertexFunction = library.makeFunction(name: "snowGlobeVertex")
    descriptor.fragmentFunction = library.makeFunction(name: "snowGlobeFragment")
    descriptor.colorAttachments[0].pixelFormat = Self.pixelFormat
    guard let pipeline = try? device.makeRenderPipelineState(descriptor: descriptor) else { return nil }

    self.queue = queue
    self.pipeline = pipeline
    self.village = village
  }
}
