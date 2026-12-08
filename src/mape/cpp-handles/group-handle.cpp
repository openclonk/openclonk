/*
 * mape - C4 C4Landscape::Active().txt editor
 *
 * Copyright (c) 2005-2009, Armin Burgmeier
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */

#include "C4Include.h"
#include "c4group/C4Group.h"
#include "mape/cpp-handles/group-handle.h"

#include <cstring>

#define GROUP_TO_HANDLE(group) (reinterpret_cast<C4GroupHandle*>(group))
#define HANDLE_TO_GROUP(handle) (reinterpret_cast<C4Group*>(handle))

extern "C" {

C4GroupHandle* c4_group_handle_new(void)
{
  return GROUP_TO_HANDLE(new C4Group);
}

void c4_group_handle_free(C4GroupHandle* handle)
{
  delete HANDLE_TO_GROUP(handle);
}

const gchar* c4_group_handle_get_error(C4GroupHandle* handle)
{
  return HANDLE_TO_GROUP(handle)->GetError();
}

gboolean c4_group_handle_open(C4GroupHandle* handle, const gchar* path, gboolean create)
{
  return HANDLE_TO_GROUP(handle)->Open(path, create);
}

gboolean c4_group_handle_open_as_child(C4GroupHandle* handle, C4GroupHandle* mother, const gchar* name, gboolean exclusive, gboolean create)
{
  return HANDLE_TO_GROUP(handle)->OpenAsChild(HANDLE_TO_GROUP(mother),
                                              name, exclusive, create);
}

const gchar* c4_group_handle_get_name(C4GroupHandle* handle)
{
  return HANDLE_TO_GROUP(handle)->GetName();
}

gchar* c4_group_handle_get_full_name(C4GroupHandle* handle)
{
  std::string name = HANDLE_TO_GROUP(handle)->GetFullName();
  return g_strdup(name.c_str());
}

// The C interface hands out entry names in caller-provided buffers
static void CopyEntryName(const std::string &name, gchar *filename)
{
  std::memcpy(filename, name.c_str(), name.size() + 1);
}

void c4_group_handle_reset_search(C4GroupHandle* handle)
{
  HANDLE_TO_GROUP(handle)->ResetSearch();
}

gboolean c4_group_handle_find_next_entry(C4GroupHandle* handle, const gchar* wildcard, gsize* size, gchar* filename, gboolean start_at_filename)
{
  std::string name(start_at_filename && filename ? filename : "");
  bool found_entry = HANDLE_TO_GROUP(handle)->FindNextEntry(wildcard, &name, size, start_at_filename);
  if (found_entry && filename) CopyEntryName(name, filename);
  return found_entry;
}

gboolean c4_group_handle_access_next_entry(C4GroupHandle* handle, const gchar* wildcard, gsize* size, gchar* filename, gboolean start_at_filename)
{
  std::string name(start_at_filename && filename ? filename : "");
  bool found_entry = HANDLE_TO_GROUP(handle)->AccessNextEntry(wildcard, size, &name, start_at_filename);
  if (found_entry && filename) CopyEntryName(name, filename);
  return found_entry;
}

gboolean c4_group_handle_access_entry(C4GroupHandle* handle, const gchar* wildcard, gsize* size, gchar* filename, gboolean needs_to_be_a_group)
{
  std::string name;
  bool found_entry = HANDLE_TO_GROUP(handle)->AccessEntry(wildcard, size, &name, needs_to_be_a_group);
  if (found_entry && filename) CopyEntryName(name, filename);
  return found_entry;
}

gsize c4_group_handle_accessed_entry_size(C4GroupHandle* handle)
{
  return HANDLE_TO_GROUP(handle)->AccessedEntrySize();
}

gboolean c4_group_handle_read(C4GroupHandle* handle, gpointer buffer, gsize size)
{
  return HANDLE_TO_GROUP(handle)->Read(buffer, size);
}

gboolean c4_group_handle_is_folder(C4GroupHandle* handle)
{
	C4Group *group = HANDLE_TO_GROUP(handle);
	return group->IsOpen() && !group->IsPacked();
}

} /* extern "C" */
