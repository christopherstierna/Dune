#include "Check.hpp"

#include <cmath>
#include <limits>
#include <numbers>
#include <random>

#include <Dune/Math.hpp>

namespace {
using namespace dune;
constexpr double tolerance = 1e-11;
constexpr double halfPi = std::numbers::pi / 2;

template <std::size_t N> void CheckIdentity(const Matrix<double, N, N> &actual) {
  const auto error = actual - Matrix<double, N, N>::Identity();
  for (const double value : error.elements) {
    CHECK(std::abs(value) < tolerance);
  }
}

void TestMatrices() {
  constexpr Matrix<int, 2, 3> a{ 1, 2, 3, 4, 5, 6 };
  constexpr Matrix<int, 3, 2> b{ 6, 5, 4, 3, 2, 1 };
  static_assert(a * b == Matrix2<int>{ 20, 14, 56, 41 });
  static_assert(Transpose(a) * Vector2i{ 1, 2 } == Vector3i{ 9, 12, 15 });
  static_assert(Transpose(Transpose(a)) == a);
  static_assert(Trace(a * b) == 61);
  static_assert(Determinant(Matrix2d{ 0, 1, 1, 0 }) == -1);
  static_assert(Inverse(Matrix2d{ 0, 1, 1, 0 }) == Matrix2d{ 0, 1, 1, 0 });
  static_assert(!Inverse(Matrix2d{ 1, 2, 2, 4 }));
  static_assert(!Inverse(Matrix2d{}));

  const Matrix3d normal{ 3, 0, 2, 2, 0, -2, 0, 1, 1 };
  CHECK(std::abs(Determinant(normal) - 10) < tolerance);
  CHECK(Inverse(normal));
  CheckIdentity(normal * Inverse(normal).value());

  const Matrix3d scaled{ 1e-160, 0, 0, 0, 1e160, 0, 0, 0, 1 };
  CHECK(Inverse(scaled));
  CheckIdentity(scaled * Inverse(scaled).value());

  const Matrix2d illConditioned{ 1, 1, 1, 1 + std::numeric_limits<double>::epsilon() };
  CHECK(!Inverse(illConditioned));
  CHECK(Inverse(illConditioned, 0.0));
  CHECK(!Inverse(Matrix2d{ std::numeric_limits<double>::infinity(), 0, 1, 1 }));
  CHECK(!Inverse(Matrix2d::Identity(), -1.0));

  std::mt19937 engine{ 27 };
  std::uniform_real_distribution<double> random{ -1., 1. };
  for (int i = 0; i < 100; ++i) {
    Matrix4d matrix;
    for (double &element : matrix.elements) {
      element = random(engine);
    }
    // Strict diagonal dominance keeps the random inputs away from singularity.
    matrix = matrix + Matrix4d::Identity() * 5;
    const auto inverse = Inverse(matrix);
    CHECK(inverse);
    CheckIdentity(matrix * *inverse);
    CheckIdentity(*inverse * matrix);
  }
}

void TestVectors() {
  constexpr Vector2d x{ 1, 0 };
  constexpr Vector2d y{ 0, 1 };
  CHECK(std::abs(AngleBetween(x, y).value() - halfPi) < tolerance);
  CHECK(!AngleBetween(x, {}));
  CHECK(std::abs(AngleBetween(x, { 1, 1e-12 }).value() - 1e-12) < 1e-20);
  CHECK(Project(Vector2d{ 4, 5 }, x) == Vector2d{ 4, 0 });
  CHECK(!Project(x, {}));
  CHECK(Reflect(Vector2d{ 1, -2 }, y) == Vector2d{ 1, 2 });
  CHECK(Refract(-y, y, 0.67) == -y);
  CHECK(!Refract(Vector2d{ 0.8, -0.6 }, y, 1.5));
  CHECK(!Refract(-y, y, 0));
  CHECK(ClosestPointOnSegment(Vector2d{ 0.3, 1 }, {}, x) == Vector2d{ 0.3, 0 });
  CHECK(ClosestPointOnSegment(x, y, y) == y);

  const auto weights = Barycentric(Vector2d{ 0.25, 0.25 }, {}, x, y);
  CHECK(weights == Vector3d{ 0.5, 0.25, 0.25 });
  CHECK(!Barycentric(x, {}, x, -x));
  constexpr double largest = std::numeric_limits<double>::max();
  CHECK(ClosestPointOnSegment(y, -x * largest, x * largest) == Vector2d{});
  CHECK(Refract(-y, y, largest) == -y);
  CHECK(!Refract(Vector2d{ 1e-10, -1 }, y, 2e10));
  CHECK(!Project({ largest, std::numeric_limits<double>::infinity() }, y));
  const auto projected = Project(Vector2d{ largest, largest }, x + y);
  CHECK(projected && Distance(*projected / largest, x + y) < tolerance);
  for (const double sx : { 1e-290, 1e290, largest }) {
    for (const double sy : { 1e-290, 1e290, largest }) {
      CHECK(Barycentric(Vector2d{ sx / 4, sy / 4 }, {}, x * sx, y * sy) == weights);
    }
  }
  CHECK(Barycentric(Vector2d{ 2, 2 }, {}, x, y)->x < 0);

  std::mt19937 engine{ 97 };
  for (int i = 0; i < 100; ++i) {
    CHECK(Length(SampleDisk<double>(engine)) <= 1 + tolerance);
    CHECK(std::abs(Length(SampleSphere<double>(engine)) - 1) < tolerance);
  }
}

void TestRotations() {
  const Vector3d x{ 1, 0, 0 };
  const Vector3d y{ 0, 1, 0 };
  const Vector3d z{ 0, 0, 1 };
  CHECK(!Normalize(Quaterniond{ 0, 0, 0, 0 }));
  CHECK(!AxisAngle(Vector3d{}, halfPi));
  const auto turn = AxisAngle(z * 3, halfPi);
  CHECK(turn);
  CHECK(Distance(Rotate(*turn, x), y) < tolerance);
  CHECK(Distance(Rotate(Conjugate(*turn), y), x) < tolerance);
  CHECK(Distance(Rotate(*turn * *turn, x), -x) < tolerance);
  CHECK(Distance(TransformPoint(Rotation(*turn), x).value(), y) < tolerance);

  const auto halfway = Slerp(Quaterniond{}, *turn, 0.5);
  CHECK(Distance(Rotate(halfway, x), Normalize(x + y).value()) < tolerance);
  CHECK(Slerp(Quaterniond{}, Quaterniond{ -1, 0, 0, 0 }, 0.5) == Quaterniond{});

  for (const double pitch : { -halfPi, -1.0, 0.0, 1.0, halfPi }) {
    const auto original = FromEuler(Vector3d{ 0.5, pitch, -0.7 });
    const auto reconstructed = FromEuler(ToEuler(original));
    CheckIdentity(Rotation(original) * Transpose(Rotation(reconstructed)));
  }

  constexpr auto offset = Translation(Vector3d{ 1, 2, 3 });
  constexpr auto scale = Scaling(Vector3d{ 2, 3, 4 });
  static_assert(TransformPoint(offset * scale, { 2, 3, 5 }) == Vector3d{ 5, 11, 23 });
  static_assert(ToMatrix(Transform2D::Translation({ 4, 6 })) * Vector3f{ 1, 2, 1 } == Vector3f{ 5, 8, 1 });
}

void TestCameras() {
  CHECK(!Perspective(1., 0., 1., 100.));
  CHECK(!Perspective(0., 1., 1., 100.));
  CHECK(!Perspective(1., 1., 0., 100.));
  CHECK(!Perspective(1., 1., 1., 1.));
  CHECK(!Orthographic(-1., 1., 0., 0., 1., 100.));
  CHECK(!LookAt(Vector3d{}, {}, { 0, 1, 0 }));
  CHECK(!LookAt(Vector3d{}, { 0, 0, -1 }, { 0, 0, 1 }));
  CHECK(!ExtractFrustum(Matrix4d{}));
  CHECK(!TransformPoint(Matrix4d{}, {}));

  for (const auto hand : { Handedness::Right, Handedness::Left }) {
    const double sign = hand == Handedness::Right ? -1. : 1.;
    const auto view = LookAt(Vector3d{ 1, 2, 3 }, { 1, 2, 3 + sign }, { 0, 1, 0 }, hand);
    CHECK(view && TransformPoint(*view, { 1, 2, 3 }) == Vector3d{});
    for (const auto depth : { ClipDepth::MinusOneToOne, ClipDepth::ZeroToOne }) {
      const double nearDepth = depth == ClipDepth::MinusOneToOne ? -1. : 0.;
      const ProjectionConvention convention{ hand, depth };
      const auto perspective = Perspective(halfPi, 2., 1., 10., convention);
      const auto orthographic = Orthographic(-2., 2., -1., 1., 1., 10., convention);
      CHECK(perspective && orthographic);
      for (const auto &matrix : { *perspective, *orthographic }) {
        const auto first = TransformPoint(matrix, { 2, 1, sign });
        const auto last = TransformPoint(matrix, { 0, 0, 10 * sign });
        CHECK(first && Distance(*first, { 1, 1, nearDepth }) < tolerance);
        CHECK(last && Distance(*last, { 0, 0, 1 }) < tolerance);
        const auto inverse = Inverse(matrix);
        CHECK(inverse);
        CheckIdentity(matrix * *inverse);

        const auto frustum = ExtractFrustum(matrix, depth);
        CHECK(frustum && frustum->Contains({ 0, 0, sign * 2 }));
        CHECK(frustum->Contains({ 2, 1, sign }, tolerance));
        CHECK(!frustum->Contains({ 0, 0, sign * 11 }));
        CHECK(!frustum->Contains({ 0, 0, sign * 0.5 }));
        CHECK(!frustum->Contains({ 0, 5, sign * 2 }));
        CHECK(frustum->MayIntersect({ { -1, -1, -5 }, { 1, 1, 5 } }));
        CHECK(!frustum->MayIntersect({ { 50, 50, -5 }, { 60, 60, 5 } }));
      }
    }
  }
}

void TestIntersections() {
  constexpr AxisAlignedBox<double> box{ { -1, -1, -1 }, { 1, 1, 1 } };
  static_assert(box.Contains({ 1, 1, 1 }));
  static_assert(Intersects(box, { { 1, 1, 1 }, { 3, 3, 3 } }));
  static_assert(!Intersects(box, { { 1.1, 1.1, 1.1 }, { 3, 3, 3 } }));
  static_assert(ClosestPoint(Vector3d{ -3, 0, 2 }, box) == Vector3d{ -1, 0, 1 });
  static_assert(!AxisAlignedBox<int>{ { 1, 1, 1 }, { 0, 0, 0 } }.Valid());

  const Ray<double> toward{ { 4, 1, 0 }, { -2, 0, 0 } };
  const auto hit = Intersection(toward, box);
  CHECK(hit && hit->enter == 1.5 && hit->exit == 2.5);
  CHECK(toward.At(hit->enter) == Vector3d{ 1, 1, 0 });
  CHECK(Intersection(Ray<double>{ {}, { 1, 0, 0 } }, box)->enter == 0);
  CHECK(!Intersection(Ray<double>{ {}, { 0, 0, 0 } }, box));
  CHECK(!Intersection(Ray<double>{ { 4, 0, 0 }, { 1, 0, 0 } }, box));
  CHECK(!Intersection(Ray<double>{ { 4, 2, 0 }, { -1, 0, 0 } }, box));

  const OrientedBox<double> oriented{ { 0, 1, 0 },
                                      { 2, 1, 1 },
                                      AxisAngle(Vector3d{ 0, 0, 1 }, halfPi).value() };
  CHECK(oriented.Contains({ 0, 2.5, 0 }));
  CHECK(!oriented.Contains({ 1.5, 1, 0 }));
  const auto rotatedHit = Intersection(toward, oriented);
  CHECK(rotatedHit && std::abs(rotatedHit->enter - 1.5) < tolerance);

  const OrientedBox<double> cube{ {}, { 1, 1, 1 }, {} };
  CHECK(Intersects(cube, { { 2, 2, 2 }, { 1, 1, 1 }, {} }));
  CHECK(!Intersects(cube, { { 2.1, 2, 2 }, { 1, 1, 1 }, {} }));
  CHECK(Intersects(cube, { { 2.1, 2, 2 }, { 1, 1, 1 }, {} }, 0.11));
  CHECK(!Intersects(cube, cube, -1));
  CHECK(ClosestPoint(Vector3d{}, oriented) == Vector3d{});
  const OrientedBox<double> invalid{ {}, { 0, -1, 0 }, {} };
  CHECK(!ClosestPoint(Vector3d{}, invalid));
  CHECK(!Intersects(invalid, cube));

  // The six face normals all overlap. The long edges separate along Z.
  const OrientedBox<double> horizontal{ {}, { 4, 0.1, 0.1 }, *AxisAngle(Vector3d{ 1, 0, 0 }, halfPi / 2) };
  const OrientedBox<double> vertical{ { 0, 0, 1 },
                                      { 0.1, 4, 0.1 },
                                      *AxisAngle(Vector3d{ 0, 1, 0 }, halfPi / 2) };
  CHECK(!Intersects(horizontal, vertical));
  CHECK(!Intersects(vertical, horizontal));

  const Plane<double> plane{ { 1, 0, 0 }, -1 };
  CHECK(Intersection(toward, plane) == 1.5);
  CHECK(!Intersection(Ray<double>{ { 0, 0, 0 }, { 0, 0, 1 } }, plane));
  CHECK(!Intersection(Ray<double>{ { 0, 0, 0 }, { -1, 0, 0 } }, plane));
}
void TestRandomGeometry() {
  std::mt19937 engine{ 2048 };
  std::uniform_real_distribution<double> unit{ 0, 1 };
  for (int i = 0; i < 2048; ++i) {
    const auto turn = *AxisAngle(SampleSphere<double>(engine), 4 * halfPi * unit(engine));
    const auto center = SampleSphere<double>(engine) * 10.;
    const auto direction = Rotate(turn, { 1, 0, 0 });
    CHECK(Distance(Rotate(Conjugate(turn), direction), Vector3d{ 1, 0, 0 }) < tolerance);
    const OrientedBox<double> box{ center, { 1, 2, 3 }, turn };
    const auto outside = center + direction * 4.;
    const auto nearest = ClosestPoint(outside, box);
    CHECK(nearest && Distance(*nearest, center + direction) < tolerance);
    const auto hit = Intersection(Ray<double>{ outside, -direction }, box);
    CHECK(hit && std::abs(hit->enter - 3) < tolerance && std::abs(hit->exit - 5) < tolerance);
    const OrientedBox<double> other{ center + direction * (1. + 2. * unit(engine)), box.halfSize, turn };
    CHECK(Intersects(box, other) == (Distance(center, other.center) <= 2));
    CHECK(Intersects(box, other) == Intersects(other, box));

    const double sx = std::ldexp(1., static_cast<int>(unit(engine) * 1800) - 900);
    const double sy = std::ldexp(1., static_cast<int>(unit(engine) * 1800) - 900);
    const double u = unit(engine);
    const double v = unit(engine);
    const auto weights = Barycentric(Vector2d{ u * sx, v * sy }, {}, { sx, 0 }, { 0, sy });
    CHECK(weights && Distance(*weights, { 1 - u - v, u, v }) < tolerance);
  }
}
} // namespace

int main() {
  TestMatrices();
  TestVectors();
  TestRotations();
  TestCameras();
  TestIntersections();
  TestRandomGeometry();
}
