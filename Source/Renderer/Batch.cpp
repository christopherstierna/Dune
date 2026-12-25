#include "Internal.hpp"

#include <algorithm>
#include <utility>

namespace dune::detail {
namespace {
bool CanMerge(const Batch &group, Rectu region, std::size_t extra, const GpuTexture *source,
              const GpuTexture *next, std::span<const Vector2f> clips) {
  if (group.count == Batch::Limit || source != group.source.get() || next != group.next.get() ||
      extra > group.vertices.size() - group.vertexCount ||
      !std::ranges::equal(clips, std::span{ group.clips }.first(group.clipCount))) {
    return false;
  }

  // Rectangles of different sizes share an instanced grid. Bound wasted
  // threads to one per useful pixel, including for very wide or tall draws.
  const std::uint64_t width = std::max(region.width, group.grid.x);
  const auto height = std::max(region.height, group.grid.y);
  if (width * height * (group.count + 1) > 2 * (group.area + region.width * region.height)) {
    return false;
  }
  for (unsigned i = 0; i < group.count; ++i) {
    if (Intersection(region, group.commands[i].region)) {
      return false;
    }
  }
  return true;
}
} // namespace

bool Gpu::Draw(DrawCommand command, std::span<const Vector2f> vertices,
               const std::shared_ptr<GpuTexture> &source, const std::shared_ptr<GpuTexture> &next,
               std::span<const Vector2f> clips) {
  if (batch.count && !CanMerge(batch, command.region, vertices.size(), source.get(), next.get(), clips)) {
    FlushBatch();
  }
  if (!batch.count) {
    batch.source = source;
    batch.next = next;
    batch.clipCount = static_cast<unsigned>(clips.size());
    std::ranges::copy(clips, batch.clips.begin());
  }
  command.vertexOffset = batch.vertexCount;
  batch.commands[batch.count++] = command;
  batch.grid.x = std::max(batch.grid.x, command.region.width);
  batch.grid.y = std::max(batch.grid.y, command.region.height);
  batch.area += command.region.width * command.region.height;
  if (vertices.size() > batch.vertices.size()) {
    // Large strokes already reside in reusable renderer scratch. Submit
    // directly so the batch never needs an unbounded allocation.
    Submit(vertices);
    return true;
  }
  std::ranges::copy(vertices, batch.vertices.begin() + batch.vertexCount);
  batch.vertexCount += static_cast<unsigned>(vertices.size());
  return batch.count == 1;
}

void Gpu::Submit(std::span<const Vector2f> vertices) {
  const auto reset = [&] {
    batch.source.reset();
    batch.next.reset();
    batch.count = batch.vertexCount = batch.clipCount = 0;
    batch.grid = {};
    batch.area = 0;
  };
  try {
    Encode(batch, vertices);
  } catch (...) {
    reset();
    throw;
  }
  reset();
}

void Gpu::FlushBatch() {
  if (batch.count) {
    Submit(std::span{ batch.vertices }.first(batch.vertexCount));
  }
}
} // namespace dune::detail
