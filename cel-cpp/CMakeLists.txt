# Copyright 2026 Google LLC
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     https://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# ------------------------------------------------------------------------------
# Generated Protobuf Sources & Embedded Well-Known Type Descriptor Sets
# ------------------------------------------------------------------------------

set(_cel_cpp_gen_dir "${PROJECT_BINARY_DIR}/gen")

cel_cpp_generate_protos(
  TARGET cel_cpp_proto
  EXPORT_NAME proto
  OUT_DIR "${_cel_cpp_gen_dir}"
  IMPORT_DIRS
    "${_CEL_CPP_CEL_SPEC_PROTO_DIR}"
    "${_CEL_CPP_PROTOBUF_WKT_INCLUDE_DIR}"
  PROTOS
    cel/expr/syntax.proto
    cel/expr/checked.proto
    cel/expr/value.proto
    cel/expr/eval.proto
    cel/expr/explain.proto
)

set(_cel_cpp_empty_desc_inc "${_cel_cpp_gen_dir}/cel-cpp/internal/empty_descriptor_set_embed.inc")
cel_cpp_embed_descriptor_set(
  OUT_INC "${_cel_cpp_empty_desc_inc}"
  IMPORT_DIRS "${_CEL_CPP_PROTOBUF_WKT_INCLUDE_DIR}"
  PROTOS
    google/protobuf/empty.proto
)

set(_cel_cpp_minimal_desc_inc "${_cel_cpp_gen_dir}/cel-cpp/internal/minimal_descriptor_set_embed.inc")
cel_cpp_embed_descriptor_set(
  OUT_INC "${_cel_cpp_minimal_desc_inc}"
  IMPORT_DIRS "${_CEL_CPP_PROTOBUF_WKT_INCLUDE_DIR}"
  PROTOS
    google/protobuf/any.proto
    google/protobuf/duration.proto
    google/protobuf/struct.proto
    google/protobuf/timestamp.proto
    google/protobuf/wrappers.proto
)

# ------------------------------------------------------------------------------
# Common Abseil Dependency Bundle
# ------------------------------------------------------------------------------

set(_cel_cpp_absl_deps
  absl::absl_check
  absl::absl_log
  absl::algorithm_container
  absl::any_invocable
  absl::base
  absl::bind_front
  absl::bits
  absl::btree
  absl::check
  absl::cleanup
  absl::compare
  absl::config
  absl::cord
  absl::core_headers
  absl::die_if_null
  absl::dynamic_annotations
  absl::fixed_array
  absl::flat_hash_map
  absl::flat_hash_set
  absl::function_ref
  absl::hash
  absl::inlined_vector
  absl::memory
  absl::no_destructor
  absl::node_hash_map
  absl::node_hash_set
  absl::nullability
  absl::optional
  absl::overload
  absl::source_location
  absl::span
  absl::status
  absl::status_builder
  absl::status_macros
  absl::statusor
  absl::str_format
  absl::string_view
  absl::strings
  absl::strings_resize_and_overwrite
  absl::synchronization
  absl::time
  absl::type_traits
  absl::utility
  absl::variant
)

# ------------------------------------------------------------------------------
# 1. cel_cpp::common — Frontend-safe core (AST, types, decls, internal, WKT)
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME common
  SRCS
    "${_cel_cpp_empty_desc_inc}"
    "${_cel_cpp_minimal_desc_inc}"
    common/any.cc
    common/ast.cc
    common/ast/constant_proto.cc
    common/ast/expr_proto.cc
    common/ast/metadata.cc
    common/ast/navigable_ast_kinds.cc
    common/ast/source_info_proto.cc
    common/ast_rewrite.cc
    common/ast_traverse.cc
    common/constant.cc
    common/container.cc
    common/decl.cc
    common/descriptor_pool_type_introspector.cc
    common/expr.cc
    common/format_type_name.cc
    common/kind.cc
    common/memory.cc
    common/minimal_descriptor_database.cc
    common/minimal_descriptor_pool.cc
    common/navigable_ast.cc
    common/operators.cc
    common/signature.cc
    common/source.cc
    common/type.cc
    common/type_introspector.cc
    common/type_spec_resolver.cc
    common/types/basic_struct_type.cc
    common/types/enum_type.cc
    common/types/function_type.cc
    common/types/function_type_pool.cc
    common/types/list_type.cc
    common/types/list_type_pool.cc
    common/types/map_type.cc
    common/types/map_type_pool.cc
    common/types/message_type.cc
    common/types/opaque_type.cc
    common/types/opaque_type_pool.cc
    common/types/optional_type.cc
    common/types/struct_type.cc
    common/types/type_pool.cc
    common/types/type_type.cc
    common/types/type_type_pool.cc
    eval/public/ast_traverse.cc
    eval/public/source_position.cc
    extensions/protobuf/internal/map_reflection.cc
    internal/empty_descriptors.cc
    internal/lexis.cc
    internal/minimal_descriptors.cc
    internal/new.cc
    internal/proto_time_encoding.cc
    internal/string_pool.cc
    internal/strings.cc
    internal/time.cc
    internal/utf8.cc
    internal/well_known_types.cc
    tools/navigable_ast.cc
  DEPS
    cel_cpp::proto
    protobuf::libprotobuf
    ${_cel_cpp_absl_deps}
)

# ------------------------------------------------------------------------------
# 2. cel_cpp::parser — Pratt parser (EXCLUDE_CEL_ANTLR_PARSER) & macros
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME parser
  SRCS
    parser/internal/ast_factory.cc
    parser/internal/lexer.cc
    parser/internal/pratt_parser.cc
    parser/internal/pratt_parser_worker.cc
    parser/macro.cc
    parser/macro_expr_factory.cc
    parser/macro_registry.cc
    parser/parser.cc
    parser/parser_subset_factory.cc
    parser/standard_macros.cc
  DEFINES
    EXCLUDE_CEL_ANTLR_PARSER
  DEPS
    cel_cpp::common
    cel_cpp::proto
)

# ------------------------------------------------------------------------------
# 3. cel_cpp::checker — Type checker & standard declarations
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME checker
  SRCS
    checker/internal/builtins_arena.cc
    checker/internal/field_path.cc
    checker/internal/namespace_generator.cc
    checker/internal/proto_type_mask.cc
    checker/internal/proto_type_mask_registry.cc
    checker/internal/type_check_env.cc
    checker/internal/type_checker_builder_impl.cc
    checker/internal/type_checker_impl.cc
    checker/internal/type_inference_context.cc
    checker/optional.cc
    checker/standard_library.cc
    checker/type_check_issue.cc
    checker/type_checker.cc
    checker/type_checker_builder_factory.cc
    checker/type_checker_subset_factory.cc
    checker/type_validation.cc
    checker/validation_result.cc
  DEPS
    cel_cpp::common
    cel_cpp::parser
    cel_cpp::proto
)

# ------------------------------------------------------------------------------
# 4. cel_cpp::validator — AST validators
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME validator
  SRCS
    validator/ast_depth_validator.cc
    validator/bind_nesting_validator.cc
    validator/comprehension_nesting_validator.cc
    validator/homogeneous_literal_validator.cc
    validator/regex_validator.cc
    validator/timestamp_literal_validator.cc
    validator/validator.cc
  DEPS
    cel_cpp::checker
    cel_cpp::common
    re2::re2
)

# ------------------------------------------------------------------------------
# 5. cel_cpp::compiler — Unified CEL compiler
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME compiler
  SRCS
    compiler/compiler.cc
    compiler/compiler_factory.cc
    compiler/compiler_library_subset_factory.cc
    compiler/optional.cc
    compiler/standard_library.cc
  DEPS
    cel_cpp::checker
    cel_cpp::common
    cel_cpp::parser
    cel_cpp::validator
)

# ------------------------------------------------------------------------------
# 6. cel_cpp::optimizer — AST optimizer
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME optimizer
  SRCS
    optimizer/ast_mutator.cc
    optimizer/optimizer.cc
    optimizer/optimizer_expr_factory.cc
    optimizer/optimizer_issue.cc
  DEPS
    cel_cpp::checker
    cel_cpp::common
)

# ------------------------------------------------------------------------------
# 7. cel_cpp::runtime — Evaluator, runtime, values, protobuf adapters & tools
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME runtime
  SRCS
    base/attribute.cc
    base/attribute_matcher.cc
    base/function_result_set.cc
    base/internal/unknown_set.cc
    base/operators.cc
    common/ast_proto.cc
    common/decl_proto.cc
    common/expr_printer.cc
    common/function_descriptor.cc
    common/internal/attribute_trail.cc
    common/internal/byte_string.cc
    common/internal/unknowns.cc
    common/internal/value_conversion.cc
    common/legacy_value.cc
    common/reference.cc
    common/type_proto.cc
    common/typeinfo.cc
    common/value.cc
    common/values/bool_value.cc
    common/values/bytes_value.cc
    common/values/custom_list_value.cc
    common/values/custom_map_value.cc
    common/values/custom_struct_value.cc
    common/values/double_value.cc
    common/values/duration_value.cc
    common/values/error_value.cc
    common/values/int_value.cc
    common/values/legacy_list_value.cc
    common/values/legacy_map_value.cc
    common/values/legacy_struct_value.cc
    common/values/list_value.cc
    common/values/map_value.cc
    common/values/message_value.cc
    common/values/null_value.cc
    common/values/opaque_value.cc
    common/values/optional_value.cc
    common/values/parsed_json_list_value.cc
    common/values/parsed_json_map_value.cc
    common/values/parsed_json_value.cc
    common/values/parsed_map_field_value.cc
    common/values/parsed_message_value.cc
    common/values/parsed_repeated_field_value.cc
    common/values/string_value.cc
    common/values/struct_value.cc
    common/values/struct_value_builder.cc
    common/values/timestamp_value.cc
    common/values/type_value.cc
    common/values/uint_value.cc
    common/values/unknown_value.cc
    common/values/value_builder.cc
    eval/compiler/cel_expression_builder_flat_impl.cc
    eval/compiler/check_ast_extensions.cc
    eval/compiler/comprehension_vulnerability_check.cc
    eval/compiler/constant_folding.cc
    eval/compiler/flat_expr_builder.cc
    eval/compiler/flat_expr_builder_extensions.cc
    eval/compiler/instrumentation.cc
    eval/compiler/qualified_reference_resolver.cc
    eval/compiler/regex_precompilation_optimization.cc
    eval/compiler/resolver.cc
    eval/eval/bitset_steps.cc
    eval/eval/cel_expression_flat_impl.cc
    eval/eval/container_access_step.cc
    eval/eval/create_list_step.cc
    eval/eval/create_map_step.cc
    eval/eval/create_struct_step.cc
    eval/eval/equality_steps.cc
    eval/eval/evaluator_core.cc
    eval/eval/evaluator_stack.cc
    eval/eval/function_step.cc
    eval/eval/optional_or_step.cc
    eval/eval/regex_match_step.cc
    eval/eval/select_step.cc
    eval/eval/shadowable_value_step.cc
    eval/eval/ternary_step.cc
    eval/internal/adapter_activation_impl.cc
    eval/internal/cel_value_equal.cc
    eval/internal/errors.cc
    eval/public/activation.cc
    eval/public/activation_bind_helper.cc
    eval/public/ast_rewrite.cc
    eval/public/builtin_func_registrar.cc
    eval/public/cel_attribute.cc
    eval/public/cel_function.cc
    eval/public/cel_function_registry.cc
    eval/public/cel_number.cc
    eval/public/cel_options.cc
    eval/public/cel_type_registry.cc
    eval/public/cel_value.cc
    eval/public/cel_value_clone.cc
    eval/public/comparison_functions.cc
    eval/public/container_function_registrar.cc
    eval/public/containers/container_backed_map_impl.cc
    eval/public/containers/field_access.cc
    eval/public/containers/internal_field_backed_list_impl.cc
    eval/public/containers/internal_field_backed_map_impl.cc
    eval/public/equality_function_registrar.cc
    eval/public/logical_function_registrar.cc
    eval/public/set_util.cc
    eval/public/structs/cel_proto_descriptor_pool_builder.cc
    eval/public/structs/cel_proto_wrap_util.cc
    eval/public/structs/cel_proto_wrap_value_to_message.cc
    eval/public/structs/cel_proto_wrapper.cc
    eval/public/structs/field_access_impl.cc
    eval/public/structs/proto_message_type_adapter.cc
    eval/public/structs/protobuf_descriptor_type_provider.cc
    eval/public/transform_utility.cc
    eval/public/unknown_function_result_set.cc
    eval/public/value_export_util.cc
    extensions/protobuf/bind_proto_to_activation.cc
    extensions/protobuf/enum_adapter.cc
    extensions/protobuf/internal/qualify.cc
    extensions/protobuf/memory_manager.cc
    extensions/protobuf/runtime_adapter.cc
    internal/arena_tree.cc
    internal/json.cc
    internal/message_equality.cc
    internal/names.cc
    internal/network_addr.cc
    internal/overflow.cc
    runtime/activation.cc
    runtime/bind_proto_to_activation.cc
    runtime/comprehension_vulnerability_check.cc
    runtime/constant_folding.cc
    runtime/function_registry.cc
    runtime/internal/convert_constant.cc
    runtime/internal/errors.cc
    runtime/internal/legacy_runtime_type_provider.cc
    runtime/internal/runtime_env.cc
    runtime/internal/runtime_impl.cc
    runtime/internal/runtime_type_provider.cc
    runtime/optional_types.cc
    runtime/reference_resolver.cc
    runtime/regex_precompilation.cc
    runtime/runtime_builder_factory.cc
    runtime/standard/arithmetic_functions.cc
    runtime/standard/comparison_functions.cc
    runtime/standard/container_functions.cc
    runtime/standard/container_membership_functions.cc
    runtime/standard/equality_functions.cc
    runtime/standard/logical_functions.cc
    runtime/standard/regex_functions.cc
    runtime/standard/string_functions.cc
    runtime/standard/time_functions.cc
    runtime/standard/type_conversion_functions.cc
    runtime/standard_functions.cc
    runtime/standard_runtime_builder_factory.cc
    runtime/type_registry.cc
    tools/branch_coverage.cc
    tools/cel_field_extractor.cc
    tools/cel_unparser.cc
    tools/descriptor_pool_builder.cc
    tools/proto_to_predicate.cc
  DEPS
    cel_cpp::common
    cel_cpp::proto
    re2::re2
)

# ------------------------------------------------------------------------------
# 8. cel_cpp::extensions — Standard extensions & optimized runtime builders
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME extensions
  SRCS
    eval/public/cel_expr_builder_factory.cc
    eval/public/string_extension_func_registrar.cc
    extensions/bindings_ext.cc
    extensions/comprehensions_v2.cc
    extensions/comprehensions_v2_functions.cc
    extensions/comprehensions_v2_macros.cc
    extensions/encoders.cc
    extensions/formatting.cc
    extensions/lists_functions.cc
    extensions/math_ext.cc
    extensions/math_ext_decls.cc
    extensions/math_ext_macros.cc
    extensions/network_ext.cc
    extensions/proto_ext.cc
    extensions/regex_ext.cc
    extensions/regex_functions.cc
    extensions/select_optimization.cc
    extensions/set_membership_optimization.cc
    extensions/sets_functions.cc
    extensions/strings.cc
    runtime/optimized_runtime_builder_factory.cc
  DEPS
    cel_cpp::checker
    cel_cpp::common
    cel_cpp::compiler
    cel_cpp::parser
    cel_cpp::runtime
    cel_cpp::validator
    re2::re2
)

# ------------------------------------------------------------------------------
# 9. cel_cpp::env — CEL environment configuration (YAML support deferred)
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME env
  SRCS
    env/config.cc
    env/env.cc
    env/env_runtime.cc
    env/env_std_extensions.cc
    env/internal/ext_registry.cc
    env/internal/runtime_ext_registry.cc
    env/runtime_std_extensions.cc
    env/type_info.cc
  DEPS
    cel_cpp::checker
    cel_cpp::common
    cel_cpp::compiler
    cel_cpp::extensions
    cel_cpp::parser
    cel_cpp::runtime
)

# ------------------------------------------------------------------------------
# 10. cel_cpp::policy — CEL policy compiler (YAML parser deferred)
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME policy
  SRCS
    policy/cel_policy.cc
    policy/cel_policy_parse_context.cc
    policy/cel_policy_parse_result.cc
    policy/cel_policy_validation_result.cc
    policy/compiler.cc
    policy/internal/issue_reporter.cc
    policy/internal/yaml_string_element_scanner.cc
  DEPS
    cel_cpp::checker
    cel_cpp::common
    cel_cpp::compiler
    cel_cpp::optimizer
)

# ------------------------------------------------------------------------------
# Umbrella Target: cel_cpp::cel_cpp
# ------------------------------------------------------------------------------

cel_cpp_cc_library(
  NAME cel_cpp
  INTERFACE
  DEPS
    cel_cpp::compiler
    cel_cpp::env
    cel_cpp::extensions
    cel_cpp::optimizer
    cel_cpp::policy
    cel_cpp::runtime
)

# ------------------------------------------------------------------------------
# Unit Tests (CTest) — Pure unit tests without conformance/runfiles/data deps
# ------------------------------------------------------------------------------

if(CEL_CPP_BUILD_TESTING)
  cel_cpp_cc_library(
    NAME testing
    TESTONLY
    SRCS
      internal/testing.cc
    DEPS
      cel_cpp::common
      absl::status_matchers
      GTest::gmock_main
  )

  # Base tests
  cel_cpp_cc_test(NAME base_attribute_test SRCS base/attribute_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME base_attribute_matcher_test SRCS base/attribute_matcher_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME base_operators_test SRCS base/operators_test.cc DEPS cel_cpp::runtime)

  # Checker tests
  cel_cpp_cc_test(NAME checker_type_check_issue_test SRCS checker/type_check_issue_test.cc DEPS cel_cpp::checker)
  cel_cpp_cc_test(NAME checker_validation_result_test SRCS checker/validation_result_test.cc DEPS cel_cpp::checker)
  cel_cpp_cc_test(NAME checker_type_validation_test SRCS checker/type_validation_test.cc DEPS cel_cpp::checker)
  cel_cpp_cc_test(NAME checker_internal_namespace_generator_test SRCS checker/internal/namespace_generator_test.cc DEPS cel_cpp::checker)
  cel_cpp_cc_test(NAME checker_internal_field_path_test SRCS checker/internal/field_path_test.cc DEPS cel_cpp::checker)

  # Common tests
  cel_cpp_cc_test(NAME common_expr_printer_test SRCS common/expr_printer_test.cc DEPS cel_cpp::runtime cel_cpp::parser)
  cel_cpp_cc_test(NAME common_ast_test SRCS common/ast_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_expr_test SRCS common/expr_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_navigable_ast_test SRCS common/navigable_ast_test.cc DEPS cel_cpp::common cel_cpp::parser)
  cel_cpp_cc_test(NAME common_reference_test SRCS common/reference_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME common_ast_rewrite_test SRCS common/ast_rewrite_test.cc DEPS cel_cpp::common cel_cpp::parser)
  cel_cpp_cc_test(NAME common_ast_traverse_test SRCS common/ast_traverse_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_constant_test SRCS common/constant_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_any_test SRCS common/any_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_kind_test SRCS common/kind_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_source_test SRCS common/source_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_allocator_test SRCS common/allocator_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_minimal_descriptor_pool_test SRCS common/minimal_descriptor_pool_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_minimal_descriptor_database_test SRCS common/minimal_descriptor_database_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_container_test SRCS common/container_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_ast_expr_proto_test SRCS common/ast/expr_proto_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_ast_metadata_test SRCS common/ast/metadata_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_ast_navigable_ast_internal_test SRCS common/ast/navigable_ast_internal_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME common_internal_unknowns_test SRCS common/internal/unknowns_test.cc DEPS cel_cpp::runtime)

  if(TARGET absl::hash_testing)
    cel_cpp_cc_test(
      NAME common_arena_string_test
      SRCS common/arena_string_test.cc common/arena_string_view_test.cc
      DEPS cel_cpp::common absl::hash_testing
    )
    cel_cpp_cc_test(
      NAME common_typeinfo_test
      SRCS common/typeinfo_test.cc
      DEPS cel_cpp::runtime absl::hash_testing
    )
  endif()

  if(TARGET absl::cord_test_helpers)
    cel_cpp_cc_test(
      NAME common_arena_string_pool_test
      SRCS common/arena_string_pool_test.cc
      DEPS cel_cpp::common absl::cord_test_helpers
    )
    cel_cpp_cc_test(
      NAME common_internal_byte_string_test
      SRCS common/internal/byte_string_test.cc
      DEPS cel_cpp::runtime absl::cord_test_helpers
    )
    cel_cpp_cc_test(
      NAME internal_strings_test
      SRCS internal/strings_test.cc
      DEPS cel_cpp::common absl::cord_test_helpers
    )
  endif()

  # Env tests
  cel_cpp_cc_test(NAME env_config_test SRCS env/config_test.cc DEPS cel_cpp::env)
  cel_cpp_cc_test(NAME env_internal_ext_registry_test SRCS env/internal/ext_registry_test.cc DEPS cel_cpp::env)

  # Eval tests
  cel_cpp_cc_test(NAME eval_compiler_check_ast_extensions_test SRCS eval/compiler/check_ast_extensions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_compiler_qualified_reference_resolver_test SRCS eval/compiler/qualified_reference_resolver_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_eval_comprehension_slots_test SRCS eval/eval/comprehension_slots_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_eval_evaluator_stack_test SRCS eval/eval/evaluator_stack_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_eval_regex_match_step_test SRCS eval/eval/regex_match_step_test.cc DEPS cel_cpp::runtime cel_cpp::parser)
  cel_cpp_cc_test(NAME eval_public_cel_attribute_test SRCS eval/public/cel_attribute_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_activation_test SRCS eval/public/activation_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_ast_traverse_test SRCS eval/public/ast_traverse_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_cel_function_registry_test SRCS eval/public/cel_function_registry_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_cel_function_adapter_test SRCS eval/public/cel_function_adapter_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_cel_type_registry_test SRCS eval/public/cel_type_registry_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_builtin_func_test SRCS eval/public/builtin_func_test.cc DEPS cel_cpp::cel_cpp)
  cel_cpp_cc_test(NAME eval_public_source_position_test SRCS eval/public/source_position_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME eval_public_unknown_attribute_set_test SRCS eval/public/unknown_attribute_set_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_unknown_function_result_set_test SRCS eval/public/unknown_function_result_set_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_unknown_set_test SRCS eval/public/unknown_set_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_set_util_test SRCS eval/public/set_util_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_cel_number_test SRCS eval/public/cel_number_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_containers_container_backed_map_impl_test SRCS eval/public/containers/container_backed_map_impl_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_structs_trivial_legacy_type_info_test SRCS eval/public/structs/trivial_legacy_type_info_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_public_structs_legacy_type_provider_test SRCS eval/public/structs/legacy_type_provider_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME eval_tests_unknowns_end_to_end_test SRCS eval/tests/unknowns_end_to_end_test.cc DEPS cel_cpp::cel_cpp)

  # Extensions tests
  cel_cpp_cc_test(NAME extensions_sets_functions_test SRCS extensions/sets_functions_test.cc DEPS cel_cpp::cel_cpp)
  cel_cpp_cc_test(NAME extensions_protobuf_memory_manager_test SRCS extensions/protobuf/memory_manager_test.cc DEPS cel_cpp::runtime)

  # Internal tests
  cel_cpp_cc_test(NAME internal_align_test SRCS internal/align_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_arena_tree_test SRCS internal/arena_tree_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME internal_new_test SRCS internal/new_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_re2_options_test SRCS internal/re2_options_test.cc DEPS cel_cpp::common re2::re2)
  cel_cpp_cc_test(NAME internal_overflow_test SRCS internal/overflow_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME internal_number_test SRCS internal/number_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_string_pool_test SRCS internal/string_pool_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_lexis_test SRCS internal/lexis_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_proto_util_test SRCS internal/proto_util_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME internal_time_test SRCS internal/time_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_names_test SRCS internal/names_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME internal_to_address_test SRCS internal/to_address_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_empty_descriptors_test SRCS internal/empty_descriptors_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_message_type_name_test SRCS internal/message_type_name_test.cc DEPS cel_cpp::common)
  cel_cpp_cc_test(NAME internal_network_addr_test SRCS internal/network_addr_test.cc DEPS cel_cpp::runtime)

  # Parser tests (Pratt parser)
  cel_cpp_cc_test(NAME parser_macro_registry_test SRCS parser/macro_registry_test.cc DEPS cel_cpp::parser)
  cel_cpp_cc_test(NAME parser_macro_expr_factory_test SRCS parser/macro_expr_factory_test.cc DEPS cel_cpp::parser)
  cel_cpp_cc_test(
    NAME parser_parser_test
    SRCS parser/parser_test.cc
    DEFINES EXCLUDE_CEL_ANTLR_PARSER
    DEPS cel_cpp::parser cel_cpp::runtime
  )
  cel_cpp_cc_test(NAME parser_standard_macros_test SRCS parser/standard_macros_test.cc DEPS cel_cpp::parser)
  cel_cpp_cc_test(NAME parser_internal_ast_factory_test SRCS parser/internal/ast_factory_test.cc DEPS cel_cpp::parser)
  cel_cpp_cc_test(NAME parser_internal_lexer_test SRCS parser/internal/lexer_test.cc DEPS cel_cpp::parser)
  cel_cpp_cc_test(NAME parser_internal_pratt_parser_test SRCS parser/internal/pratt_parser_test.cc DEPS cel_cpp::parser cel_cpp::runtime)

  # Policy tests
  cel_cpp_cc_test(NAME policy_cel_policy_test SRCS policy/cel_policy_test.cc DEPS cel_cpp::policy)
  cel_cpp_cc_test(NAME policy_internal_yaml_string_element_scanner_test SRCS policy/internal/yaml_string_element_scanner_test.cc DEPS cel_cpp::policy)

  # Runtime tests
  cel_cpp_cc_test(NAME runtime_function_registry_test SRCS runtime/function_registry_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_embedder_context_test SRCS runtime/embedder_context_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_internal_issue_collector_test SRCS runtime/internal/issue_collector_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_internal_function_adapter_test SRCS runtime/internal/function_adapter_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_comparison_functions_test SRCS runtime/standard/comparison_functions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_equality_functions_test SRCS runtime/standard/equality_functions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_container_functions_test SRCS runtime/standard/container_functions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_type_conversion_functions_test SRCS runtime/standard/type_conversion_functions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_arithmetic_functions_test SRCS runtime/standard/arithmetic_functions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_time_functions_test SRCS runtime/standard/time_functions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_string_functions_test SRCS runtime/standard/string_functions_test.cc DEPS cel_cpp::runtime)
  cel_cpp_cc_test(NAME runtime_standard_regex_functions_test SRCS runtime/standard/regex_functions_test.cc DEPS cel_cpp::runtime)

  # Tools & validator tests
  cel_cpp_cc_test(NAME tools_cel_field_extractor_test SRCS tools/cel_field_extractor_test.cc DEPS cel_cpp::runtime cel_cpp::parser)
  cel_cpp_cc_test(NAME tools_cel_unparser_test SRCS tools/cel_unparser_test.cc DEPS cel_cpp::runtime cel_cpp::parser)
  cel_cpp_cc_test(NAME tools_navigable_ast_test SRCS tools/navigable_ast_test.cc DEPS cel_cpp::common cel_cpp::parser)
  cel_cpp_cc_test(NAME validator_validator_test SRCS validator/validator_test.cc DEPS cel_cpp::validator)
endif()
