// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "object/C4ObjectHandle.h"

#include <gtest/gtest.h>
#include <optional>

namespace
{
struct Target
{
	C4GenerationalHandle<Target>::Source handles;
};
}

TEST(ObjectHandle, RebindingStartsANewGeneration)
{
	Target first, second;
	C4GenerationalHandle<Target>::Source slot;
	auto old = slot.Bind(first);
	auto current = slot.Bind(second);
	EXPECT_EQ(old.Get(), nullptr);
	EXPECT_EQ(current.Get(), &second);
}

TEST(ObjectHandle, ReactivationDoesNotReviveOldReferences)
{
	Target target;
	EXPECT_FALSE(target.handles.HasGeneration());
	auto first = target.handles.Bind(target);
	auto second = target.handles.Bind(target);
	EXPECT_EQ(first.Get(), &target);
	target.handles.Invalidate();
	target.handles.Invalidate();
	auto reactivated = target.handles.Bind(target);
	EXPECT_EQ(first.Get(), nullptr);
	EXPECT_EQ(second.Get(), nullptr);
	EXPECT_EQ(reactivated.Get(), &target);
}

TEST(ObjectHandle, ReusingStorageCannotReviveCopiedHandle)
{
	std::optional<Target> slot(std::in_place);
	auto handle = slot->handles.Bind(*slot);
	auto copy = handle;
	slot.reset();
	EXPECT_EQ(handle.Get(), nullptr);
	slot.emplace();
	auto next = slot->handles.Bind(*slot);
	EXPECT_EQ(copy.Get(), nullptr);
	EXPECT_EQ(next.Get(), &*slot);
}

TEST(ObjectHandle, DragImageCanExpireIndependentlyOfSource)
{
	Target source, image;
	auto pressed = source.handles.Bind(source);
	auto graphic = image.handles.Bind(image);
	image.handles.Invalidate();
	EXPECT_EQ(pressed.Get(), &source);
	EXPECT_EQ(graphic.Get(), nullptr);
}
