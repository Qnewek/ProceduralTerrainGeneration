#pragma once

#include <type_traits>
#include <vector>
#include <GL/glew.h>

#include "Renderer.h"

struct VertexBufferElement
{
	unsigned int type;
	unsigned int count;
	unsigned char normalized;

	static unsigned int GetSizeOfType(unsigned int type)
	{
		switch (type)
		{
		case GL_FLOAT:			return 4;
		case GL_UNSIGNED_INT:	return 4;
		case GL_UNSIGNED_BYTE:	return 1;
		}
		ASSERT(false);
		return 0;
	}
};

class VertexBufferLayout
{
private:
	std::vector<VertexBufferElement> m_Elements;
	unsigned int m_Stride=0;
public:

	//Appends count components of T (float, unsigned int or unsigned char, the last normalized). One template with if constexpr instead of
	//explicit specializations inside the class, which only MSVC accepts
	template<typename T>
	void Push(unsigned int count)
	{
		if constexpr (std::is_same_v<T, float>) {
			Append(GL_FLOAT, count, GL_FALSE);
		}
		else if constexpr (std::is_same_v<T, unsigned int>) {
			Append(GL_UNSIGNED_INT, count, GL_FALSE);
		}
		else if constexpr (std::is_same_v<T, unsigned char>) {
			Append(GL_UNSIGNED_BYTE, count, GL_TRUE);
		}
		else {
			static_assert(!sizeof(T), "VertexBufferLayout::Push: float, unsigned int or unsigned char only");
		}
	}

	inline const std::vector<VertexBufferElement>& GetElements() const { return m_Elements; }
	inline unsigned int GetStride() const { return m_Stride; }

private:
	void Append(unsigned int type, unsigned int count, unsigned char normalized)
	{
		m_Elements.push_back({ type, count, normalized });
		m_Stride += VertexBufferElement::GetSizeOfType(type) * count;
	}
};