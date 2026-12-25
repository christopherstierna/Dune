#include "../Examples/Renderer/Webcam.hpp"

#include "Check.hpp"

int main() {
  using namespace dune;
  Renderer canvas{ Size2u{ 8, 8 } };
  std::optional<Texture> texture;

  // A synthetic landscape frame keeps the test independent of camera and display access.
  Image frame{ { 4, 2 }, Color::Red };
  frame.At({ 0, 0 }) = Color::Blue;
  webcam::DrawFrame(canvas, texture, frame);
  const auto first = canvas.ReadPixels();
  CHECK(first && first->At({ 0, 1 }) == Color::Black && first->At({ 7, 6 }) == Color::Black);
  CHECK(first->At({ 0, 2 }) == Color::Blue && first->At({ 7, 5 }) == Color::Red);

  const auto original = *texture;
  webcam::DrawFrame(canvas, texture, Image{ { 4, 2 }, Color::Green });
  const auto second = canvas.ReadPixels();
  const auto updated = canvas.ReadPixels(original);
  CHECK(second && second->At({ 0, 2 }) == Color::Green);
  CHECK(updated && updated->At({ 0, 0 }) == Color::Green);

  webcam::DrawFrame(canvas, texture, Image{ { 2, 4 }, Color::White });
  const auto portrait = canvas.ReadPixels();
  CHECK(portrait && portrait->At({ 1, 0 }) == Color::Black && portrait->At({ 6, 7 }) == Color::Black);
  CHECK(portrait->At({ 2, 0 }) == Color::White && portrait->At({ 5, 7 }) == Color::White);
}
