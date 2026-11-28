#pragma once

#include "glm/glm.hpp"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include "Shader.h"
#include <memory>

enum class CameraMovement
{
	FORWARD,
	BACKWARD,
	LEFT,
	RIGHT,
	UP,
	DOWN,
	ROTATE
};

class Camera
{
private:
	//"Camera" tab and the Output panel (RenderPanels::CameraSettings / CameraOutput)
	friend struct RenderPanels;

	unsigned int screenWidth, screenHeight;
	float yaw, pitch, xpos, ypos;
	float initSpeed, speed, sensitivity, fov;
	bool mouseControl;

	glm::vec3 position, front, up, right;
	glm::vec2 viewDist;
	glm::mat4 view, projection;

	void UpdateCameraVectors(CameraMovement movement);
	glm::mat4 ComputeView() const;
	glm::mat4 ComputeProjection() const;
public:
	Camera(const unsigned int ScreenWidth, const unsigned int ScreenHeight, glm::vec3 _position, float cameraSpeed, float renderDistance);
	~Camera();

	//@param typing - keys go to a text field of the UI, so they must not steer the camera
	glm::vec3 SteerCamera(GLFWwindow* window, float deltaTime, bool yAxisMovement, bool typing);
	void RotateCamera(GLFWwindow* window);

	glm::mat4* GetViewMatrix();
	glm::mat4* GetProjectionMatrix();
	glm::vec3 GetPosition() const { return position; }
	glm::vec3 GetFront() const { return front; }
	//Degrees
	float GetFov() const { return fov; }
	//Degrees per pixel of mouse movement
	float GetSensitivity() const { return sensitivity; }
	//World units per second
	float GetSpeed() const { return initSpeed; }
	//projection * view as GetProjectionMatrix and GetViewMatrix give them for the current position and settings
	glm::mat4 GetViewProjection() const { return ComputeProjection() * ComputeView(); }

	//true while the mouse steers the camera (M)
	bool MouseControl() const { return mouseControl; }
	void EnableMouseControl(GLFWwindow* window);
	void DisableMouseControl(GLFWwindow* window);

	void SetCameraConfig(glm::vec3 position, glm::vec3 front, glm::vec3 up, float yaw, float pitch, float speed, float sensitivity, float fov);
	void SetViewDist(glm::vec2 value) { viewDist = value; }
	void SetYaw(float value) { yaw = value; }
	void SetPitch(float value) { pitch = value; }
	void SetPosition(glm::vec3 value) { position = value; }
	//Moves the camera to _position and turns it towards target (pitch limited to +-89 degrees)
	void LookAt(glm::vec3 _position, glm::vec3 target);
	//Moves the camera to _position and turns it to the given angles in degrees (pitch limited to +-89 degrees)
	void SetView(glm::vec3 _position, float _yaw, float _pitch);
	void SetSpeed(float value) { speed = value; initSpeed = value; }
	void SetSensitivity(float value) { sensitivity = value; }
	void SetFov(float value) { fov = value; }
	void SetScreenSize(unsigned int width, unsigned int height);

	float GetYaw() const{ return yaw; }
	float GetPitch() const{ return pitch; }
	float& GetSpeedRef() { return initSpeed; }
	float& GetFovRef()  { return fov; }
	float& GetSensitivityRef() { return sensitivity; }
	glm::vec2& GetViewDist() { return viewDist; }
	float GetRenderDistance() const { return viewDist.y; }
};