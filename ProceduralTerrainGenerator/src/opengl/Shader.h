#pragma once
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "glm/glm.hpp"

//Shader program built from source files. Sources may use #include "file" (path relative to the including file; every file is pasted
//once per stage, however the path to it is spelled). Compiler errors name a file by its number in #line ("12(34)" = line 34 of file 12):
//the log after them lists the numbers (0 = the stage file itself).
class Shader
{
private:
	unsigned int m_RendererID;
	//Stage type (GL_VERTEX_SHADER, ...) and source file of every stage, kept for Reload()
	std::vector<std::pair<unsigned int, std::string>> m_Stages;
	std::unordered_map<std::string, int> m_UniformLocationCache;
public:
	Shader(const std::string& vertexFilepath, const std::string& fragmentFilepath);
	Shader(const std::string& filepath);
	Shader(const std::string& vertexFilepath, const std::string& fragmentFilepath, const std::string& tessControlFilepath, const std::string& tessEvaluationFilepath);
	~Shader();
	Shader(const Shader&) = delete;
	Shader& operator=(const Shader&) = delete;

	//@return a compute program; check IsValid(), as for the constructors
	static std::unique_ptr<Shader> Compute(const std::string& computeFilepath);
	//@return false if the program could not be built
	bool IsValid() const { return m_RendererID != 0; }

	//Rebuilds the program from the source files. On a compile or link error the current program is kept.
	//@return true if the new program replaced the old one
	bool Reload();

	void Bind() const;
	void Unbind() const;

	//uniforms
	void SetUniform1f(const std::string& name, float value);
	void SetUniform2f(const std::string& name, float v0, float v1);
	void SetUniform2i(const std::string& name, int v0, int v1);
	void SetUniform4f(const std::string& name, float v0, float v1, float v2, float v3);
	void SetUniform1i(const std::string& name, int value);
	//An int array uniform (name of the array, without [0])
	void SetUniform1iv(const std::string& name, int count, const int* values);
	//A vec3 array uniform (name of the array, without [0])
	void SetUniform3fvArray(const std::string& name, int count, const glm::vec3* values);
	//A vec4 array uniform (name of the array, without [0])
	void SetUniform4fvArray(const std::string& name, int count, const glm::vec4* values);
	void SetUniform1ui(const std::string& name, unsigned int value);
	void SetUniform3fv(const std::string& name, glm::vec3 v);
	void SetUniformMat4f(const std::string& name, const glm::mat4& matrix);
	void SetUniformMat3f(const std::string& name, const glm::mat3& matrix);

	void SetMaterialUniforms(glm::vec3 ambient, glm::vec3 diffuse, glm::vec3 specular, float shininess);
	void SetMVP(const glm::mat4& model, const glm::mat4& view, const glm::mat4& projection);
	void SetViewPos(const glm::vec3& viewPos);
	void SetModel(const glm::mat4& model);
	void SetView(const glm::mat4& view);
	void SetProjection(const glm::mat4& projection);

	unsigned int GetRendererID() const { return m_RendererID; }
private:
	explicit Shader(std::vector<std::pair<unsigned int, std::string>> stages);
	//Reads a source file and expands #include directives recursively
	//@param files - normalized paths of the files of this stage so far; a file's number in #line is its index. The file is added to it
	//@return the expanded source, or nothing if a file could not be read or an #include is malformed
	static std::optional<std::string> ParseShader(const std::string& filepath, std::vector<std::string>& files);
	//@param files - the files of the source (ParseShader), listed with their numbers after a compile error
	static unsigned int CompileShader(unsigned int type, const std::string& source, const std::vector<std::string>& files);
	static const char* ShaderTypeName(unsigned int type);
	bool CheckLinkStatus(unsigned int program);
	//Compiles and links all stages
	//@return program id, or 0 on any error
	unsigned int BuildProgram();
	int GetUniformLocation(const std::string& name);
};
