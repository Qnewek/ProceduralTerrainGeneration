#pragma once

class Camera;
class LightSource;
class Renderer;

//What a mode gets every frame from the application: the renderer, the camera and the light of the frame, and its time
struct RenderContext {
	Renderer& renderer;
	Camera& camera;
	LightSource& light;
	float deltaTime = 0.0f;		//seconds since the last frame, at most 0.1
};
