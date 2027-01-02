// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#ifdef CHATTERINO_HAVE_PLUGINS

#    include "controllers/plugins/SolTypes.hpp"  // IWYU pragma: keep
#    include "Test.hpp"

#    include <QJsonArray>
#    include <QJsonObject>
#    include <QJsonValue>

// Test conversions of types from and into Lua.

namespace chatterino::lua {

// MARK: QJsonValue

TEST(SolTypes, QJsonValueFromLua)
{
    sol::state state;
    state.open_libraries(sol::lib::base, sol::lib::coroutine);
    ASSERT_TRUE(state
                    .safe_script(R"(
            a_bool_f = false
            a_bool_t = true
            a_int = 123
            a_float = 1.25
            a_string = "abcde"
            function a_fn() end
            a_thread = coroutine.create(function() end)
            a_tbl = {123, thing = "wow", abc = 12}
        )")
                    .valid());
    // nil/null from chatterino.json.
    state["a_light_nil"] = static_cast<void *>(nullptr);
    state["a_light_nonnil"] = reinterpret_cast<void *>(0x1234);
    std::vector<int> thing;
    state["a_userdata"] = thing;

    QJsonValue aBoolF = state["a_bool_f"];
    ASSERT_EQ(aBoolF, false);
    QJsonValue aBoolT = state["a_bool_t"];
    ASSERT_EQ(aBoolT, true);
    QJsonValue aInt = state["a_int"];
    ASSERT_EQ(aInt, 123);
    QJsonValue aFloat = state["a_float"];
    ASSERT_EQ(aFloat, 1.25);
    QJsonValue aString = state["a_string"];
    ASSERT_EQ(aString, "abcde");
    QJsonValue aTbl = state["a_tbl"];
    QJsonObject tblExp{{"thing", "wow"}, {"abc", 12}};
    ASSERT_EQ(aTbl, tblExp);

    QJsonValue aNil = state["a_nil"];
    ASSERT_EQ(aNil, QJsonValue(QJsonValue::Null));
    QJsonValue aLightNil = state["a_light_nil"];
    ASSERT_EQ(aLightNil, QJsonValue(QJsonValue::Null));

    ASSERT_FALSE(state.get<std::optional<QJsonValue>>("a_fn").has_value());
    ASSERT_FALSE(state.get<std::optional<QJsonValue>>("a_thread").has_value());
    ASSERT_FALSE(
        state.get<std::optional<QJsonValue>>("a_light_nonnil").has_value());
    ASSERT_FALSE(
        state.get<std::optional<QJsonValue>>("a_userdata").has_value());
}

TEST(SolTypes, QJsonValueToLua)
{
    sol::state state;
    state.open_libraries(sol::lib::base);

    state["v_null"] = QJsonValue(QJsonValue::Null);
    state["v_undef"] = QJsonValue(QJsonValue::Undefined);
    state["v_bool_f"] = QJsonValue(false);
    state["v_bool_t"] = QJsonValue(true);
    state["v_int"] = QJsonValue(123);
    state["v_float"] = QJsonValue(1.25);
    state["v_str"] = QJsonValue("hello");
    state["v_arr"] = QJsonValue(QJsonArray{1, "two", true});
    state["v_obj"] = QJsonValue(QJsonObject{{"a", 1}, {"b", "two"}});

    ASSERT_TRUE(state
                    .safe_script(R"(
            assert(v_null == nil) -- not a lightuserdata like chatterino.json
            assert(v_undef == nil)
            assert(v_bool_f == false)
            assert(v_bool_t == true)
            assert(v_int == 123)
            assert(v_float == 1.25)
            assert(v_str == "hello")
            assert(type(v_arr) == "table" and #v_arr == 3)
            assert(v_arr[0] == nil and v_arr[1] == 1 and v_arr[2] == "two" and v_arr[3] == true)
            assert(type(v_obj) == "table" and v_obj.a == 1 and v_obj.b == "two")
        )")
                    .valid());
}

// MARK: QJsonObject

TEST(SolTypes, QJsonObjectFromLua)
{
    sol::state state;
    ASSERT_TRUE(state
                    .safe_script(R"(
            a_empty = {}
            a_array = {1, 2, 3, 5}
            a_object = {thing=123, other="wow"}
            a_mixed = {1, 2, thing = false, wow = 1.25}
            a_nested = { abc = {4, def = "ghi"}, uhm = "yeah"}
            a_with_func = {abc = "def", f = function() end}
            a_bool = true
            a_int = 123
            a_str = "abc"
        )")
                    .valid());
    ASSERT_EQ(QJsonObject(state["a_empty"]), QJsonObject{});
    ASSERT_EQ(QJsonObject(state["a_array"]), QJsonObject{});
    QJsonObject exp{{"thing", 123}, {"other", "wow"}};
    ASSERT_EQ(QJsonObject(state["a_object"]), exp);
    exp = {{"thing", false}, {"wow", 1.25}};
    ASSERT_EQ(QJsonObject(state["a_mixed"]), exp);
    exp = {{"abc", QJsonObject{{"def", "ghi"}}}, {"uhm", "yeah"}};
    ASSERT_EQ(QJsonObject(state["a_nested"]), exp);

    ASSERT_FALSE(state.get<std::optional<QJsonObject>>("a_bool").has_value());
    ASSERT_FALSE(state.get<std::optional<QJsonObject>>("a_int").has_value());
    ASSERT_FALSE(state.get<std::optional<QJsonObject>>("a_str").has_value());

    // This is a bit special, because sol_lua_check only checks the type to be a table.
    // So even getting a std::optional<QJsonObject> out of lua will raise.
    state.set_function("special", [](const std::optional<QJsonObject> & /*o*/) {
        EXPECT_FALSE(true);
    });
    sol::protected_function_result pfn = state["special"](state["a_with_func"]);
    ASSERT_FALSE(pfn.valid());
}

TEST(SolTypes, QJsonObjectToLua)
{
    sol::state state;
    state.open_libraries(sol::lib::base);

    state["o_empty"] = QJsonObject{};
    state["o_data"] = QJsonObject{
        {"str", "abc"},
        {"num", 42},
        {"dbl", 2.5},
        {"flag", true},
        {"null_val", QJsonValue::Null},
        {"nested_obj", QJsonObject{{"inner", "ok"}}},
        {"nested_arr", QJsonArray{10, 20}},
        {"_single_underscore", "kept"},
        {"mid__double", "kept"},
        {"__index", "ignored"},
        {"__gc", "ignored"},
        {"__custom", "ignored"},
    };

    ASSERT_TRUE(state
                    .safe_script(R"(
            assert(next(o_empty) == nil)
            assert(o_data.str == "abc")
            assert(o_data.num == 42)
            assert(o_data.dbl == 2.5)
            assert(o_data.flag == true)
            assert(o_data.null_val == nil)
            assert(o_data.nested_obj.inner == "ok")
            assert(#o_data.nested_arr == 2 and o_data.nested_arr[1] == 10 and o_data.nested_arr[2] == 20)
            assert(o_data._single_underscore == "kept")
            assert(o_data.mid__double == "kept")
            assert(o_data.__index == nil)
            assert(o_data.__gc == nil)
            assert(o_data.__custom == nil)
        )")
                    .valid());
}

// MARK: QJsonArray

TEST(SolTypes, QJsonArrayToLua)
{
    sol::state state;
    state.open_libraries(sol::lib::base);

    state["a_empty"] = QJsonArray{};
    state["a_data"] = QJsonArray{
        "abc", 42, 2.5, false, QJsonObject{{"k", "v"}}, QJsonArray{7, 8},
    };

    ASSERT_TRUE(state
                    .safe_script(R"(
            assert(type(a_empty) == "table" and #a_empty == 0 and next(a_empty) == nil)
            assert(#a_data == 6)
            assert(a_data[0] == nil)
            assert(a_data[1] == "abc")
            assert(a_data[2] == 42)
            assert(a_data[3] == 2.5)
            assert(a_data[4] == false)
            assert(a_data[5].k == "v")
            assert(#a_data[6] == 2 and a_data[6][1] == 7 and a_data[6][2] == 8)
        )")
                    .valid());
}

TEST(SolTypes, QJsonArrayFromLua)
{
    sol::state state;
    ASSERT_TRUE(state
                    .safe_script(R"(
            a_empty = {}
            a_object = {thing = 123, other = "wow"}
            a_ints = {1, 2, 3, 5}
            a_mixed_types = {true, false, 123, 1.25, "abc", {k = "v"}}
            a_mixed_table = {10, 20, ignored = "yes"}
            a_with_func = {1, function() end}
            a_bool = true
            a_int = 123
            a_str = "abc"
        )")
                    .valid());
    state["a_with_light_nil"] =
        state.create_table_with(1, 42, 2, static_cast<void *>(nullptr), 3, "z");

    ASSERT_EQ(QJsonArray(state["a_empty"]), QJsonArray{});
    ASSERT_EQ(QJsonArray(state["a_object"]), QJsonArray{});
    ASSERT_EQ(QJsonArray(state["a_ints"]), (QJsonArray{1, 2, 3, 5}));
    ASSERT_EQ(
        QJsonArray(state["a_mixed_types"]),
        (QJsonArray{true, false, 123, 1.25, "abc", QJsonObject{{"k", "v"}}}));
    ASSERT_EQ(QJsonArray(state["a_mixed_table"]), (QJsonArray{10, 20}));
    ASSERT_EQ(QJsonArray(state["a_with_light_nil"]),
              (QJsonArray{42, QJsonValue::Null, "z"}));

    ASSERT_FALSE(state.get<std::optional<QJsonArray>>("a_bool").has_value());
    ASSERT_FALSE(state.get<std::optional<QJsonArray>>("a_int").has_value());
    ASSERT_FALSE(state.get<std::optional<QJsonArray>>("a_str").has_value());
    ASSERT_FALSE(state.get<std::optional<QJsonArray>>("a_nil").has_value());

    // This is a bit special, because sol_lua_check will only do a shallow check.
    state.set_function("special", [](const std::optional<QJsonArray> & /*a*/) {
        EXPECT_FALSE(true);
    });
    sol::protected_function_result pfn = state["special"](state["a_with_func"]);
    ASSERT_FALSE(pfn.valid());
}

// MARK: QJson*

TEST(SolTypes, QJsonRoundTrip)
{
    sol::state state;

    QJsonObject obj{
        {"str", "hello"},
        {"int", 99},
        {"float", 3.5},
        {"bool", true},
        {"nested", QJsonObject{{"a", "b"}, {"c", 1}}},
    };
    state["rt_obj"] = obj;
    ASSERT_EQ(QJsonObject(state["rt_obj"]), obj);

    QJsonArray arr{
        "hello", 99, 3.5, false, QJsonObject{{"a", "b"}},
    };
    state["rt_arr"] = arr;
    ASSERT_EQ(QJsonArray(state["rt_arr"]), arr);
}

// Test that we correctly update `tracking`.
TEST(SolTypes, QJsonMultiArgTracking)
{
    sol::state state;
    state.open_libraries(sol::lib::base);

    bool calledValues = false;
    state.set_function(
        "values_multi",
        [&](const QJsonValue &v1, const QJsonValue &v2, const QJsonValue &v3,
            const QJsonValue &v4, const QJsonValue &v5, const QJsonValue &v6,
            const QJsonValue &v7, int tail) {
            calledValues = true;
            EXPECT_EQ(v1, QJsonValue::Null);
            EXPECT_EQ(v2, QJsonValue::Null);
            EXPECT_EQ(v3, true);
            EXPECT_EQ(v4, 42);
            EXPECT_EQ(v5, 1.5);
            EXPECT_EQ(v6, "str");
            EXPECT_EQ(v7, (QJsonObject{{"a", 1}, {"b", "x"}}));
            EXPECT_EQ(tail, 999);
        });

    state["light_nil"] = static_cast<void *>(nullptr);
    ASSERT_TRUE(
        state
            .safe_script(
                R"(values_multi(nil, light_nil, true, 42, 1.5, "str", {a = 1, b = "x"}, 999))")
            .valid());
    ASSERT_TRUE(calledValues);

    bool calledObjArr = false;
    state.set_function("obj_arr_multi", [&](const QJsonObject &obj,
                                            const QJsonArray &arr, int tail) {
        calledObjArr = true;
        EXPECT_EQ(obj, (QJsonObject{{"a", 1}, {"b", "x"}, {"c", true}}));
        EXPECT_EQ(arr, (QJsonArray{10, 20, "y"}));
        EXPECT_EQ(tail, 777);
    });

    ASSERT_TRUE(
        state
            .safe_script(
                R"(obj_arr_multi({a = 1, b = "x", c = true}, {10, 20, "y"}, 777))")
            .valid());
    ASSERT_TRUE(calledObjArr);

    state.set_function("overloaded",
                       sol::overload(
                           [](const QJsonValue & /*v*/, int x) {
                               return x + 1;
                           },
                           [](const sol::function & /*f*/, int x) {
                               return x + 2;
                           }));

    ASSERT_TRUE(state
                    .safe_script(R"(
            assert(overloaded(123, 10) == 11)
            assert(overloaded(nil, 10) == 11)
            assert(overloaded(light_nil, 10) == 11)
            assert(overloaded("abc", 10) == 11)
            assert(overloaded({a = 1}, 10) == 11)
            assert(overloaded(function() end, 10) == 12)
        )")
                    .valid());
}

}  // namespace chatterino::lua

#endif
