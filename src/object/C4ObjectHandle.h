// Distributed under the ISC license. See COPYING.
#pragma once

#include <memory>

class C4Object;

// Main-thread, transient references only. The control block identifies a single
// generation, even if an object is reactivated or its address is reused.
// Only the source owns the token. Handles never extend the object's lifetime.
template<typename T>
class C4GenerationalHandle
{
	struct Generation
	{
		explicit Generation(T &object) : object(&object) {}
		T *object;
	};
	std::weak_ptr<Generation> generation;

public:
	class Source
	{
		std::shared_ptr<Generation> current;

	public:
		Source() = default;
		Source(const Source &) = delete;
		Source &operator=(const Source &) = delete;

		C4GenerationalHandle Bind(T &object)
		{
			if (!current || current->object != &object)
				current = std::make_shared<Generation>(object);
			C4GenerationalHandle handle;
			handle.generation = current;
			return handle;
		}

		bool HasGeneration() const { return current != nullptr; }
		void Invalidate() { current.reset(); }
	};

	// Resolve again after callbacks that can remove or deactivate the object.
	T *Get() const
	{
		const auto token = generation.lock();
		return token ? token->object : nullptr;
	}
};

using C4ObjectHandle = C4GenerationalHandle<C4Object>;
