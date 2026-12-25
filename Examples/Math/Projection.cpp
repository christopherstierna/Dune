#include <iostream>

#include <Dune/Math.hpp>

int main() {
  // Right-handed camera with depth in [0,1]. Cull a world point before projection.
  constexpr dune::ProjectionConvention convention{ .depth = dune::ClipDepth::ZeroToOne };
  const auto view = dune::LookAt(dune::Vector3f{ 0, 0, 5 }, { 0, 0, 0 }, { 0, 1, 0 }, convention.handedness);
  const auto projection = dune::Perspective(dune::ToRadians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f, convention);
  if (!view || !projection) {
    std::cerr << "Invalid camera or projection.\n";
    return 1;
  }

  const auto worldToClip = *projection * *view;
  const auto frustum = dune::ExtractFrustum(worldToClip, convention.depth);
  if (!frustum) {
    std::cerr << "Degenerate viewing volume.\n";
    return 1;
  }
  const dune::Vector3f point{ 1, 0.5f, 0 };
  if (!frustum->Contains(point)) {
    std::cout << "The point is outside the camera's view.\n";
    return 0;
  }
  const auto ndc = dune::TransformPoint(worldToClip, point);
  if (!ndc) {
    std::cerr << "Cannot project this point.\n";
    return 1;
  }
  std::cout << "Normalized position (" << ndc->x << ", " << ndc->y << "), depth " << ndc->z << '\n';
  // Unproject that screen location at the near and far planes for picking.
  const auto inverse = dune::Inverse(worldToClip);
  if (!inverse) {
    std::cerr << "Cannot invert the camera transform.\n";
    return 1;
  }
  const auto nearPoint = dune::TransformPoint(*inverse, { ndc->x, ndc->y, 0 });
  const auto farPoint = dune::TransformPoint(*inverse, { ndc->x, ndc->y, 1 });
  if (!nearPoint || !farPoint) {
    std::cerr << "Cannot unproject this location.\n";
    return 1;
  }
  const dune::Ray<float> ray{ *nearPoint, *farPoint - *nearPoint };
  const dune::AxisAlignedBox<float> box{ { -1, -1, -1 }, { 1, 1, 1 } };
  if (const auto hit = dune::Intersection(ray, box); hit && hit->enter <= 1) {
    const auto entry = ray.At(hit->enter);
    std::cout << "Box entry (" << entry.x << ", " << entry.y << ", " << entry.z << ")\n";
  }
}
