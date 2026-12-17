#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace elegoo6dof {
namespace il2cpp {

struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;
struct Il2CppClass;
struct MethodInfo;
struct FieldInfo;
struct Il2CppType;
struct Il2CppObject;
struct Il2CppException;
struct Il2CppArray;
struct Il2CppString;

struct Vector3f {
  float x;
  float y;
  float z;
};

struct Quaternionf {
  float x;
  float y;
  float z;
  float w;
};

struct Boundsf {
  Vector3f center;
  Vector3f extents;
};

using DomainGetFn = Il2CppDomain* (*)();
using DomainGetAssembliesFn = const Il2CppAssembly** (*)(const Il2CppDomain*,
                                                         size_t*);
using AssemblyGetImageFn = const Il2CppImage* (*)(const Il2CppAssembly*);
using ImageGetNameFn = const char* (*)(const Il2CppImage*);
using ImageGetClassCountFn = size_t (*)(const Il2CppImage*);
using ImageGetClassFn = const Il2CppClass* (*)(const Il2CppImage*, size_t);
using ClassFromNameFn = Il2CppClass* (*)(const Il2CppImage*, const char*,
                                         const char*);
using ClassGetNameFn = const char* (*)(Il2CppClass*);
using ClassGetNamespaceFn = const char* (*)(Il2CppClass*);
using ClassGetParentFn = Il2CppClass* (*)(Il2CppClass*);
using ClassIsSubclassOfFn = bool (*)(Il2CppClass*, Il2CppClass*, bool);
using ClassGetMethodFromNameFn = const MethodInfo* (*)(Il2CppClass*,
                                                       const char*, int);
using ClassGetMethodsFn = const MethodInfo* (*)(Il2CppClass*, void**);
using MethodGetParamCountFn = uint32_t (*)(const MethodInfo*);
using MethodGetParamFn = const Il2CppType* (*)(const MethodInfo*, uint32_t);
using ClassGetFieldFromNameFn = FieldInfo* (*)(Il2CppClass*, const char*);
using ClassGetFieldsFn = FieldInfo* (*)(Il2CppClass*, void**);
using ClassGetTypeFn = const Il2CppType* (*)(Il2CppClass*);
using TypeGetObjectFn = Il2CppObject* (*)(const Il2CppType*);
using FieldGetNameFn = const char* (*)(FieldInfo*);
using FieldGetOffsetFn = size_t (*)(FieldInfo*);
using FieldGetTypeFn = const Il2CppType* (*)(FieldInfo*);
using FieldGetFlagsFn = int (*)(FieldInfo*);
using FieldStaticGetValueFn = void (*)(FieldInfo*, void*);
using TypeGetNameFn = char* (*)(const Il2CppType*);
using FreeFn = void (*)(void*);
using ObjectGetClassFn = Il2CppClass* (*)(Il2CppObject*);
using ObjectUnboxFn = void* (*)(Il2CppObject*);
using MethodGetNameFn = const char* (*)(const MethodInfo*);
using MethodGetClassFn = Il2CppClass* (*)(const MethodInfo*);
using RuntimeInvokeFn = Il2CppObject* (*)(const MethodInfo*, void*, void**,
                                          Il2CppException**);
using ArrayLengthFn = uint32_t (*)(Il2CppArray*);

struct Api {
  HMODULE module = nullptr;
  DomainGetFn domain_get = nullptr;
  DomainGetAssembliesFn domain_get_assemblies = nullptr;
  AssemblyGetImageFn assembly_get_image = nullptr;
  ImageGetNameFn image_get_name = nullptr;
  ImageGetClassCountFn image_get_class_count = nullptr;
  ImageGetClassFn image_get_class = nullptr;
  ClassFromNameFn class_from_name = nullptr;
  ClassGetNameFn class_get_name = nullptr;
  ClassGetNamespaceFn class_get_namespace = nullptr;
  ClassGetParentFn class_get_parent = nullptr;
  ClassIsSubclassOfFn class_is_subclass_of = nullptr;
  ClassGetMethodFromNameFn class_get_method_from_name = nullptr;
  ClassGetMethodsFn class_get_methods = nullptr;
  MethodGetParamCountFn method_get_param_count = nullptr;
  MethodGetParamFn method_get_param = nullptr;
  ClassGetFieldFromNameFn class_get_field_from_name = nullptr;
  ClassGetFieldsFn class_get_fields = nullptr;
  ClassGetTypeFn class_get_type = nullptr;
  TypeGetObjectFn type_get_object = nullptr;
  FieldGetNameFn field_get_name = nullptr;
  FieldGetOffsetFn field_get_offset = nullptr;
  FieldGetTypeFn field_get_type = nullptr;
  FieldGetFlagsFn field_get_flags = nullptr;
  FieldStaticGetValueFn field_static_get_value = nullptr;
  TypeGetNameFn type_get_name = nullptr;
  FreeFn free_fn = nullptr;
  ObjectGetClassFn object_get_class = nullptr;
  ObjectUnboxFn object_unbox = nullptr;
  MethodGetNameFn method_get_name = nullptr;
  MethodGetClassFn method_get_class = nullptr;
  RuntimeInvokeFn runtime_invoke = nullptr;
  ArrayLengthFn array_length = nullptr;

  bool Resolve(HMODULE gameAssembly) {
    module = gameAssembly;
    if (!module) return false;

    auto load = [&](auto& fn, const char* name) {
      fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(
          reinterpret_cast<void*>(GetProcAddress(module, name)));
      return fn != nullptr;
    };

    bool ok = true;
    ok &= load(domain_get, "il2cpp_domain_get");
    ok &= load(domain_get_assemblies, "il2cpp_domain_get_assemblies");
    ok &= load(assembly_get_image, "il2cpp_assembly_get_image");
    ok &= load(image_get_name, "il2cpp_image_get_name");
    ok &= load(class_from_name, "il2cpp_class_from_name");
    ok &= load(class_get_name, "il2cpp_class_get_name");
    ok &= load(class_get_namespace, "il2cpp_class_get_namespace");
    ok &= load(class_is_subclass_of, "il2cpp_class_is_subclass_of");
    ok &= load(class_get_method_from_name, "il2cpp_class_get_method_from_name");
    ok &= load(class_get_field_from_name, "il2cpp_class_get_field_from_name");
    ok &= load(field_get_offset, "il2cpp_field_get_offset");
    ok &= load(object_get_class, "il2cpp_object_get_class");
    ok &= load(object_unbox, "il2cpp_object_unbox");
    ok &= load(method_get_name, "il2cpp_method_get_name");
    ok &= load(method_get_class, "il2cpp_method_get_class");
    ok &= load(runtime_invoke, "il2cpp_runtime_invoke");
    ok &= load(array_length, "il2cpp_array_length");

    // Optional helpers (resolved best-effort)
    load(class_get_methods, "il2cpp_class_get_methods");
    load(method_get_param_count, "il2cpp_method_get_param_count");
    load(method_get_param, "il2cpp_method_get_param");
    load(image_get_class_count, "il2cpp_image_get_class_count");
    load(image_get_class, "il2cpp_image_get_class");
    load(class_get_parent, "il2cpp_class_get_parent");
    load(class_get_fields, "il2cpp_class_get_fields");
    load(class_get_type, "il2cpp_class_get_type");
    load(type_get_object, "il2cpp_type_get_object");
    load(field_get_name, "il2cpp_field_get_name");
    load(field_get_type, "il2cpp_field_get_type");
    load(field_get_flags, "il2cpp_field_get_flags");
    load(field_static_get_value, "il2cpp_field_static_get_value");
    load(type_get_name, "il2cpp_type_get_name");
    load(free_fn, "il2cpp_free");

    return ok;
  }
};

}  // namespace il2cpp
}  // namespace elegoo6dof
