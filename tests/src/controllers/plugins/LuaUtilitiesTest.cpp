// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/plugins/LuaUtilitiesTest.hpp"

#include "controllers/plugins/LuaMethodRef.hpp"
#include "controllers/plugins/PluginTestApp.hpp"
#include "controllers/plugins/SignalCallback.hpp"
#include "controllers/plugins/SolTypes.hpp"
#include "Test.hpp"

namespace chatterino::lua {

// MARK: LuaFunctionRef

TEST(LuaUtilitiesFunctionRef, call)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    std::string lastCall;
    state->set_function("was_called", [&](std::string fn) {
        lastCall = std::move(fn);
    });
    state->safe_script(R"(
        function empty(...)
            assert(#{...} == 0)
            was_called("empty")
        end
        function bool(b, ...)
            assert(b == true and #{...} == 0)
            was_called("bool")
        end
        function multi(s, i, ...)
            assert(s == "foo" and i == 42)
            was_called("multi")
            return i
        end
    )");

    LuaFunctionRef fnEmpty(weak, (*state)["empty"]);
    LuaFunctionRef fnBool(weak, (*state)["bool"]);
    LuaFunctionRef fnMulti(weak, (*state)["multi"]);

    ASSERT_TRUE(fnEmpty.isAlive());
    ASSERT_TRUE(fnBool.isAlive());
    ASSERT_TRUE(fnMulti.isAlive());

    ASSERT_EQ(fnEmpty.owner(), weak);
    ASSERT_EQ(fnBool.owner(), weak);
    ASSERT_EQ(fnMulti.owner(), weak);

    ASSERT_EQ(lastCall, "");
    ASSERT_TRUE(fnEmpty.tryCall<void>(u"ctx"));
    ASSERT_EQ(lastCall, "empty");
    ASSERT_TRUE(fnBool.tryCall<void>(u"ctx", true));
    ASSERT_EQ(lastCall, "bool");
    ASSERT_EQ(fnMulti.tryCall<int>(u"ctx", "foo", 42), 42);
    ASSERT_EQ(lastCall, "multi");

    // Wrong return value.
    ASSERT_EQ(fnEmpty.tryCall<int>(u"ctx"), std::nullopt);
    ASSERT_EQ(lastCall, "empty");

    state.reset();
    app.removePlugin("plugin1");

    ASSERT_FALSE(fnEmpty.isAlive());
    ASSERT_FALSE(fnBool.isAlive());
    ASSERT_FALSE(fnMulti.isAlive());

    lastCall = "";
    ASSERT_FALSE(fnEmpty.tryCall<void>(u"ctx"));
    ASSERT_EQ(lastCall, "");
    ASSERT_FALSE(fnBool.tryCall<void>(u"ctx", true));
    ASSERT_EQ(lastCall, "");
    ASSERT_EQ(fnMulti.tryCall<int>(u"ctx", "foo", 42), std::nullopt);
    ASSERT_EQ(lastCall, "");
}

// NOLINTBEGIN(bugprone-use-after-move)
TEST(LuaUtilitiesFunctionRef, specialMembers)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    uint32_t called = 0;
    state->set_function("called", [&] {
        ++called;
    });
    state->safe_script("function foo() called() end");

    LuaFunctionRef fnDefault;
    ASSERT_FALSE(fnDefault.isAlive());
    ASSERT_NE(fnDefault.owner(), weak);
    ASSERT_EQ(fnDefault.owner(), PluginWeakRef{});
    ASSERT_FALSE(fnDefault.tryCall<void>({}));
    ASSERT_FALSE(fnDefault.tryCall<void>({}, 123, true, false));
    ASSERT_EQ(fnDefault.tryCall<int>({}), std::nullopt);
    fnDefault.reset();
    ASSERT_FALSE(fnDefault.isAlive());
    ASSERT_EQ(fnDefault.owner(), PluginWeakRef{});
    ASSERT_FALSE(fnDefault.tryCall<void>({}));

    LuaFunctionRef fnFoo(weak, (*state)["foo"]);
    ASSERT_TRUE(fnFoo.isAlive());
    ASSERT_EQ(fnFoo.owner(), weak);

    ASSERT_EQ(called, 0);
    ASSERT_TRUE(fnFoo.tryCall<void>({}));
    ASSERT_EQ(called, 1);
    ASSERT_TRUE(fnFoo.tryCall<void>({}, 123));
    ASSERT_EQ(called, 2);

    LuaFunctionRef fnFooCopy = fnFoo;
    ASSERT_TRUE(fnFoo.isAlive());
    ASSERT_TRUE(fnFooCopy.isAlive());
    ASSERT_EQ(called, 2);
    ASSERT_TRUE(fnFooCopy.tryCall<void>({}));
    ASSERT_EQ(called, 3);

    LuaFunctionRef fnFooMoved(std::move(fnFoo));
    ASSERT_FALSE(fnFoo.isAlive());
    ASSERT_TRUE(fnFooCopy.isAlive());
    ASSERT_TRUE(fnFooMoved.isAlive());
    ASSERT_EQ(fnFooMoved.owner(), weak);
    ASSERT_NE(fnFoo.owner(), weak);
    ASSERT_EQ(fnFoo.owner(), PluginWeakRef{});

    ASSERT_EQ(called, 3);
    ASSERT_FALSE(fnFoo.tryCall<void>({}));
    ASSERT_EQ(called, 3);
    ASSERT_TRUE(fnFooCopy.tryCall<void>({}));
    ASSERT_EQ(called, 4);
    ASSERT_TRUE(fnFooMoved.tryCall<void>({}));
    ASSERT_EQ(called, 5);

    LuaFunctionRef fnFooMoveAssigned;
    ASSERT_FALSE(fnFooMoveAssigned.isAlive());
    fnFooMoveAssigned = std::move(fnFooMoved);

    ASSERT_FALSE(fnFooMoved.isAlive());
    ASSERT_TRUE(fnFooMoveAssigned.isAlive());

    ASSERT_EQ(called, 5);
    ASSERT_FALSE(fnFooMoved.tryCall<void>({}));
    ASSERT_EQ(called, 5);
    ASSERT_TRUE(fnFooMoveAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 6);

    LuaFunctionRef fnFooCopyAssigned;
    ASSERT_FALSE(fnFooCopyAssigned.isAlive());
    fnFooCopyAssigned = fnFooMoveAssigned;
    ASSERT_TRUE(fnFooCopyAssigned.isAlive());
    ASSERT_TRUE(fnFooMoveAssigned.isAlive());

    ASSERT_EQ(called, 6);
    ASSERT_TRUE(fnFooMoveAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 7);
    ASSERT_TRUE(fnFooCopyAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 8);

    fnFooCopyAssigned.reset();
    ASSERT_FALSE(fnFooCopyAssigned.isAlive());
    ASSERT_NE(fnFooCopyAssigned.owner(), weak);
    ASSERT_EQ(fnFooCopyAssigned.owner(), PluginWeakRef{});
    ASSERT_FALSE(fnFooCopyAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 8);
}

TEST(LuaUtilitiesFunctionRef, expired)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    state->safe_script(R"(
        function foo() end
        function bar() end
        function baz() end
    )");

    LuaFunctionRef fnFoo(weak, (*state)["foo"]);
    LuaFunctionRef fnBar(weak, (*state)["bar"]);
    LuaFunctionRef fnBaz(weak, (*state)["baz"]);

    LuaFunctionRef copyConstructed(fnFoo);
    LuaFunctionRef copyAssigned;
    copyAssigned = fnFoo;
    LuaFunctionRef moveConstructed(std::move(fnBar));
    LuaFunctionRef moveAssigned;
    moveAssigned = std::move(fnBaz);

    ASSERT_TRUE(fnFoo.isAlive());
    ASSERT_FALSE(fnBar.isAlive());
    ASSERT_FALSE(fnBaz.isAlive());
    ASSERT_TRUE(copyConstructed.isAlive());
    ASSERT_TRUE(copyAssigned.isAlive());
    ASSERT_TRUE(moveConstructed.isAlive());
    ASSERT_TRUE(moveAssigned.isAlive());

    state.reset();
    app.removePlugin("plugin1");

    LuaFunctionRef copyConstructed2 = fnFoo;
    LuaFunctionRef copyAssigned2;
    copyAssigned2 = fnFoo;
    LuaFunctionRef moveConstructed2(std::move(moveConstructed));
    LuaFunctionRef moveAssigned2;
    moveAssigned2 = std::move(moveAssigned);

    ASSERT_FALSE(fnFoo.isAlive());
    ASSERT_FALSE(fnBar.isAlive());
    ASSERT_FALSE(fnBaz.isAlive());
    ASSERT_FALSE(copyConstructed.isAlive());
    ASSERT_FALSE(copyAssigned.isAlive());
    ASSERT_FALSE(moveConstructed.isAlive());
    ASSERT_FALSE(moveAssigned.isAlive());
    ASSERT_FALSE(copyConstructed2.isAlive());
    ASSERT_FALSE(copyAssigned2.isAlive());
    ASSERT_FALSE(moveConstructed2.isAlive());
    ASSERT_FALSE(moveAssigned2.isAlive());

    ASSERT_FALSE(fnFoo.tryCall<void>({}));
    ASSERT_FALSE(fnBar.tryCall<void>({}));
    ASSERT_FALSE(fnBaz.tryCall<void>({}));
    ASSERT_FALSE(copyConstructed.tryCall<void>({}));
    ASSERT_FALSE(copyAssigned.tryCall<void>({}));
    ASSERT_FALSE(moveConstructed.tryCall<void>({}));
    ASSERT_FALSE(moveAssigned.tryCall<void>({}));
    ASSERT_FALSE(copyConstructed2.tryCall<void>({}));
    ASSERT_FALSE(copyAssigned2.tryCall<void>({}));
    ASSERT_FALSE(moveConstructed2.tryCall<void>({}));
    ASSERT_FALSE(moveAssigned2.tryCall<void>({}));
}
// NOLINTEND(bugprone-use-after-move)

TEST(LuaUtilitiesFunctionRef, gcReleased)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak1 = plugin1->weakRef();
    std::optional state1 = plugin1->state();

    state1->safe_script(R"(
        -- Table with weak values.
        weak_refs = setmetatable({}, { __mode = "v" })
        function make_fn(key)
            local up = {} -- upvalue to be captured by the function
            local fn = function()
                return up ~= nil
            end
            weak_refs[key] = fn
            return fn
        end
        function has_ref(key)
            collectgarbage("collect")
            return weak_refs[key] ~= nil
        end
    )");

    auto makeFn = [&](const char *key) {
        return LuaFunctionRef(weak1, (*state1)["make_fn"](key));
    };
    auto hasRef = [&](const char *key) -> bool {
        return (*state1)["has_ref"](key);
    };

    // Destructor releases reference.
    {
        auto fn = makeFn("dtor");
        ASSERT_TRUE(fn.isAlive());
        ASSERT_TRUE(hasRef("dtor"));
    }
    ASSERT_FALSE(hasRef("dtor"));

    // Same for reset().
    {
        auto fn = makeFn("reset");
        ASSERT_TRUE(hasRef("reset"));
        fn.reset();
        ASSERT_FALSE(fn.isAlive());
        ASSERT_FALSE(hasRef("reset"));
    }

    // Same for assigning an empty reference.
    {
        auto fn = makeFn("assign_default");
        ASSERT_TRUE(hasRef("assign_default"));
        fn = LuaFunctionRef{};
        ASSERT_FALSE(fn.isAlive());
        ASSERT_FALSE(hasRef("assign_default"));
    }

    // Assigning references from different plugins (changing the inner weak ref).
    {
        auto *plugin2 = app.loadPlugin("plugin2");
        auto weak2 = plugin2->weakRef();
        std::optional state2 = plugin2->state();
        state2->safe_script("function other() end");

        LuaFunctionRef expiredFromPlugin2(weak2, (*state2)["other"]);
        ASSERT_TRUE(expiredFromPlugin2.isAlive());
        state2.reset();
        app.removePlugin("plugin2");
        ASSERT_FALSE(expiredFromPlugin2.isAlive());

        auto live = makeFn("assign_expired");
        ASSERT_TRUE(hasRef("assign_expired"));
        live = expiredFromPlugin2;
        ASSERT_FALSE(live.isAlive());
        ASSERT_FALSE(hasRef("assign_expired"));

        auto live2 = makeFn("expired_to_live");
        expiredFromPlugin2 = live2;
        ASSERT_TRUE(expiredFromPlugin2.isAlive());
        ASSERT_EQ(expiredFromPlugin2.tryCall<bool>({}), true);
        live2.reset();
        ASSERT_TRUE(hasRef("expired_to_live"));
        expiredFromPlugin2.reset();
        ASSERT_FALSE(hasRef("expired_to_live"));
    }

    state1.reset();
}

// MARK: SignalCallback

TEST(LuaUtilitiesSignalCallback, qObjectCompat)
{
    using mock::lua::MockQObject;

    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    std::string lastCall;
    state->set_function("was_called", [&](std::string fn) {
        lastCall = std::move(fn);
    });
    state->safe_script(R"(
        function take_empty(...)
            assert(#{...} == 0)
            was_called("empty")
        end
        function take_bool(b, ...)
            assert(b == true and #{...} == 0)
            was_called("bool")
        end
        function take_multi(qs, i, ...)
            assert(qs == "foo" and i == 42)
            was_called("multi")
        end
    )");

    MockQObject obj;
    QObject::connect(&obj, &MockQObject::empty,
                     SignalCallback(weak, (*state)["take_empty"]));
    QObject::connect(&obj, &MockQObject::boolArg,
                     SignalCallback(weak, (*state)["take_bool"]));
    QObject::connect(&obj, &MockQObject::multiArg,
                     SignalCallback(weak, (*state)["take_multi"]));

    ASSERT_EQ(lastCall, "");
    obj.empty();
    ASSERT_EQ(lastCall, "empty");
    obj.boolArg(true);
    ASSERT_EQ(lastCall, "bool");
    obj.multiArg("foo", 42);
    ASSERT_EQ(lastCall, "multi");
    lastCall = "";

    // state_view keeps a reference, so destroy it before the plugin.
    state.reset();
    app.removePlugin("plugin1");

    ASSERT_EQ(lastCall, "");
    obj.empty();
    ASSERT_EQ(lastCall, "");
    obj.boolArg(true);
    ASSERT_EQ(lastCall, "");
    obj.multiArg("foo", 42);
    ASSERT_EQ(lastCall, "");
}

TEST(LuaUtilitiesSignalCallback, pajladaSignals)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    std::string lastCall;
    state->set_function("was_called", [&](std::string fn) {
        lastCall = std::move(fn);
    });
    state->safe_script(R"(
        function take_empty(...)
            assert(#{...} == 0)
            was_called("empty")
        end
        function take_bool(b, ...)
            assert(b == true and #{...} == 0)
            was_called("bool")
        end
        function take_multi(qs, i, ...)
            assert(qs == "foo" and i == 42)
            was_called("multi")
        end
    )");

    pajlada::Signals::Signal<> empty;
    pajlada::Signals::Signal<bool> boolSignal;
    pajlada::Signals::Signal<const QString &, int> multiSignal;

    std::ignore = empty.connect(SignalCallback(weak, (*state)["take_empty"]));
    std::ignore =
        boolSignal.connect(SignalCallback(weak, (*state)["take_bool"]));
    std::ignore =
        multiSignal.connect(SignalCallback(weak, (*state)["take_multi"]));

    ASSERT_EQ(lastCall, "");
    empty.invoke();
    ASSERT_EQ(lastCall, "empty");
    boolSignal.invoke(true);
    ASSERT_EQ(lastCall, "bool");
    multiSignal.invoke("foo", 42);
    ASSERT_EQ(lastCall, "multi");
    lastCall = "";

    // state_view keeps a reference, so destroy it before the plugin.
    state.reset();
    app.removePlugin("plugin1");

    ASSERT_EQ(lastCall, "");
    empty.invoke();
    ASSERT_EQ(lastCall, "");
    boolSignal.invoke(true);
    ASSERT_EQ(lastCall, "");
    multiSignal.invoke("foo", 42);
    ASSERT_EQ(lastCall, "");
}

// MARK: LuaMethodRef

TEST(LuaUtilitiesMethodRef, tryCall)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    std::string lastCall;
    state->set_function("was_called", [&](std::string fn) {
        lastCall = std::move(fn);
    });
    sol::table myObj = state->safe_script(R"(
        local my_obj = {}
        function my_obj:empty(...)
            assert(self == my_obj and #{...} == 0)
            was_called("empty")
        end
        function my_obj:one(arg, ...)
            assert(self == my_obj and arg == 42 and #{...} == 0)
            was_called("one")
            return arg + 1
        end
        my_obj.inner = function(a, ...)
            assert(a == my_obj and #{...} == 0)
            was_called("inner")
        end
        return my_obj
    )");

    LuaMethodRef mrEmpty(weak, myObj["empty"], myObj);
    LuaMethodRef mrOne(weak, myObj["one"], myObj);
    LuaMethodRef mrInner(weak, myObj["inner"], myObj);

    ASSERT_TRUE(mrEmpty.isAlive());
    ASSERT_TRUE(mrOne.isAlive());
    ASSERT_TRUE(mrInner.isAlive());

    ASSERT_EQ(lastCall, "");
    ASSERT_TRUE(mrEmpty.tryCall<void>(u"ctx"));
    ASSERT_EQ(lastCall, "empty");
    ASSERT_EQ(mrOne.tryCall<int>(u"ctx", 42), 43);
    ASSERT_EQ(lastCall, "one");
    ASSERT_TRUE(mrInner.tryCall<void>(u"ctx"));
    ASSERT_EQ(lastCall, "inner");
    lastCall = "";
    mrInner.reset();
    ASSERT_FALSE(mrInner.isAlive());
    ASSERT_FALSE(mrInner.tryCall<void>(u"ctx"));

    // state_view keeps a reference, so destroy it before the plugin.
    state.reset();
    myObj.reset();
    app.removePlugin("plugin1");

    ASSERT_FALSE(mrEmpty.isAlive());
    ASSERT_FALSE(mrOne.isAlive());
    ASSERT_FALSE(mrInner.isAlive());

    ASSERT_EQ(lastCall, "");
    ASSERT_FALSE(mrEmpty.tryCall<void>(u"ctx"));
    ASSERT_EQ(lastCall, "");
    ASSERT_EQ(mrOne.tryCall<int>(u"ctx", 43), std::nullopt);
    ASSERT_EQ(lastCall, "");
    ASSERT_FALSE(mrInner.tryCall<int>(u"ctx"));
    ASSERT_EQ(lastCall, "");
}

// NOLINTBEGIN(bugprone-use-after-move)
TEST(LuaUtilitiesMethodRef, specialMembers)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    uint32_t called = 0;
    state->set_function("called", [&] {
        ++called;
    });
    state->safe_script(R"(
        tbl = {}
        function tbl:foo()
            assert(self == tbl)
            called()
        end
    )");

    LuaMethodRef fnDefault;
    ASSERT_FALSE(fnDefault.isAlive());
    ASSERT_NE(fnDefault.owner(), weak);
    ASSERT_EQ(fnDefault.owner(), PluginWeakRef{});
    ASSERT_FALSE(fnDefault.tryCall<void>({}));
    ASSERT_FALSE(fnDefault.tryCall<void>({}, 123, true, false));
    ASSERT_EQ(fnDefault.tryCall<int>({}), std::nullopt);
    fnDefault.reset();
    ASSERT_FALSE(fnDefault.isAlive());
    ASSERT_EQ(fnDefault.owner(), PluginWeakRef{});
    ASSERT_FALSE(fnDefault.tryCall<void>({}));

    LuaMethodRef fnFoo(weak, (*state)["tbl"]["foo"], (*state)["tbl"]);
    ASSERT_TRUE(fnFoo.isAlive());
    ASSERT_EQ(fnFoo.owner(), weak);

    ASSERT_EQ(called, 0);
    ASSERT_TRUE(fnFoo.tryCall<void>({}));
    ASSERT_EQ(called, 1);
    ASSERT_TRUE(fnFoo.tryCall<void>({}, 123));
    ASSERT_EQ(called, 2);

    LuaMethodRef fnFooCopy = fnFoo;
    ASSERT_TRUE(fnFoo.isAlive());
    ASSERT_TRUE(fnFooCopy.isAlive());
    ASSERT_EQ(called, 2);
    ASSERT_TRUE(fnFooCopy.tryCall<void>({}));
    ASSERT_EQ(called, 3);

    LuaMethodRef fnFooMoved(std::move(fnFoo));
    ASSERT_FALSE(fnFoo.isAlive());
    ASSERT_TRUE(fnFooCopy.isAlive());
    ASSERT_TRUE(fnFooMoved.isAlive());
    ASSERT_EQ(fnFooMoved.owner(), weak);
    ASSERT_NE(fnFoo.owner(), weak);
    ASSERT_EQ(fnFoo.owner(), PluginWeakRef{});

    ASSERT_EQ(called, 3);
    ASSERT_FALSE(fnFoo.tryCall<void>({}));
    ASSERT_EQ(called, 3);
    ASSERT_TRUE(fnFooCopy.tryCall<void>({}));
    ASSERT_EQ(called, 4);
    ASSERT_TRUE(fnFooMoved.tryCall<void>({}));
    ASSERT_EQ(called, 5);

    LuaMethodRef fnFooMoveAssigned;
    ASSERT_FALSE(fnFooMoveAssigned.isAlive());
    fnFooMoveAssigned = std::move(fnFooMoved);

    ASSERT_FALSE(fnFooMoved.isAlive());
    ASSERT_TRUE(fnFooMoveAssigned.isAlive());

    ASSERT_EQ(called, 5);
    ASSERT_FALSE(fnFooMoved.tryCall<void>({}));
    ASSERT_EQ(called, 5);
    ASSERT_TRUE(fnFooMoveAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 6);

    LuaMethodRef fnFooCopyAssigned;
    ASSERT_FALSE(fnFooCopyAssigned.isAlive());
    fnFooCopyAssigned = fnFooMoveAssigned;
    ASSERT_TRUE(fnFooCopyAssigned.isAlive());
    ASSERT_TRUE(fnFooMoveAssigned.isAlive());

    ASSERT_EQ(called, 6);
    ASSERT_TRUE(fnFooMoveAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 7);
    ASSERT_TRUE(fnFooCopyAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 8);

    fnFooCopyAssigned.reset();
    ASSERT_FALSE(fnFooCopyAssigned.isAlive());
    ASSERT_NE(fnFooCopyAssigned.owner(), weak);
    ASSERT_EQ(fnFooCopyAssigned.owner(), PluginWeakRef{});
    ASSERT_FALSE(fnFooCopyAssigned.tryCall<void>({}));
    ASSERT_EQ(called, 8);
}

TEST(LuaUtilitiesMethodRef, expired)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak = plugin1->weakRef();
    std::optional state = plugin1->state();

    state->safe_script(R"(
        tbl = {}
        function tbl:foo() end
        function tbl:bar() end
        function tbl:baz() end
    )");

    LuaMethodRef fnFoo(weak, (*state)["tbl"]["foo"], (*state)["tbl"]);
    LuaMethodRef fnBar(weak, (*state)["tbl"]["bar"], (*state)["tbl"]);
    LuaMethodRef fnBaz(weak, (*state)["tbl"]["baz"], (*state)["tbl"]);

    LuaMethodRef copyConstructed(fnFoo);
    LuaMethodRef copyAssigned;
    copyAssigned = fnFoo;
    LuaMethodRef moveConstructed(std::move(fnBar));
    LuaMethodRef moveAssigned;
    moveAssigned = std::move(fnBaz);

    ASSERT_TRUE(fnFoo.isAlive());
    ASSERT_FALSE(fnBar.isAlive());
    ASSERT_FALSE(fnBaz.isAlive());
    ASSERT_TRUE(copyConstructed.isAlive());
    ASSERT_TRUE(copyAssigned.isAlive());
    ASSERT_TRUE(moveConstructed.isAlive());
    ASSERT_TRUE(moveAssigned.isAlive());

    state.reset();
    app.removePlugin("plugin1");

    LuaMethodRef copyConstructed2 = fnFoo;
    LuaMethodRef copyAssigned2;
    copyAssigned2 = fnFoo;
    LuaMethodRef moveConstructed2(std::move(moveConstructed));
    LuaMethodRef moveAssigned2;
    moveAssigned2 = std::move(moveAssigned);

    ASSERT_FALSE(fnFoo.isAlive());
    ASSERT_FALSE(fnBar.isAlive());
    ASSERT_FALSE(fnBaz.isAlive());
    ASSERT_FALSE(copyConstructed.isAlive());
    ASSERT_FALSE(copyAssigned.isAlive());
    ASSERT_FALSE(moveConstructed.isAlive());
    ASSERT_FALSE(moveAssigned.isAlive());
    ASSERT_FALSE(copyConstructed2.isAlive());
    ASSERT_FALSE(copyAssigned2.isAlive());
    ASSERT_FALSE(moveConstructed2.isAlive());
    ASSERT_FALSE(moveAssigned2.isAlive());

    ASSERT_FALSE(fnFoo.tryCall<void>({}));
    ASSERT_FALSE(fnBar.tryCall<void>({}));
    ASSERT_FALSE(fnBaz.tryCall<void>({}));
    ASSERT_FALSE(copyConstructed.tryCall<void>({}));
    ASSERT_FALSE(copyAssigned.tryCall<void>({}));
    ASSERT_FALSE(moveConstructed.tryCall<void>({}));
    ASSERT_FALSE(moveAssigned.tryCall<void>({}));
    ASSERT_FALSE(copyConstructed2.tryCall<void>({}));
    ASSERT_FALSE(copyAssigned2.tryCall<void>({}));
    ASSERT_FALSE(moveConstructed2.tryCall<void>({}));
    ASSERT_FALSE(moveAssigned2.tryCall<void>({}));
}
// NOLINTEND(bugprone-use-after-move)

TEST(LuaUtilitiesMethodRef, gcReleased)
{
    testlib::PluginApplication app;

    auto *plugin1 = app.loadPlugin("plugin1");
    auto weak1 = plugin1->weakRef();
    std::optional state1 = plugin1->state();

    state1->safe_script(R"(
        -- Table with weak values.
        weak_refs = setmetatable({}, { __mode = "v" })
        function make_obj(prefix)
            local obj = {}
            local fn = function(self)
                return self == obj
            end
            obj.fn = fn
            weak_refs[prefix .. "_self"] = obj
            weak_refs[prefix .. "_fn"] = fn
            return obj
        end
        function make_fn(key)
            local up = {}
            local fn = function()
                return up ~= nil
            end
            weak_refs[key] = fn
            return fn
        end
        function has_ref(key)
            collectgarbage("collect")
            return weak_refs[key] ~= nil
        end
    )");

    auto makeMethod = [&](const char *prefix) {
        sol::table obj = (*state1)["make_obj"](prefix);
        return LuaMethodRef(weak1, obj["fn"], obj);
    };
    auto hasRef = [&](const char *key) -> bool {
        return (*state1)["has_ref"](key);
    };

    // The `self` object should not be held onto when constructing an empty ref.
    {
        sol::table obj = (*state1)["make_obj"]("invalid_fn");
        LuaMethodRef ref(weak1, sol::main_protected_function{}, obj);
        ASSERT_FALSE(ref.isAlive());
        // From the sol::table.
        ASSERT_TRUE(hasRef("invalid_fn_self"));
        ASSERT_TRUE(hasRef("invalid_fn_fn"));
        obj.reset();
        ASSERT_FALSE(hasRef("invalid_fn_self"));
        ASSERT_FALSE(hasRef("invalid_fn_fn"));
    }

    // Vice-versa: When `self` is empty, we shouldn't hold onto the function.
    {
        LuaMethodRef ref(weak1, (*state1)["make_fn"]("invalid_self_fn"),
                         sol::main_reference{});
        ASSERT_FALSE(ref.isAlive());
        ASSERT_FALSE(hasRef("invalid_self_fn"));
    }

    // Destructor should release both.
    {
        auto ref = makeMethod("dtor");
        ASSERT_TRUE(ref.isAlive());
        ASSERT_TRUE(hasRef("dtor_self"));
        ASSERT_TRUE(hasRef("dtor_fn"));
    }
    ASSERT_FALSE(hasRef("dtor_self"));
    ASSERT_FALSE(hasRef("dtor_fn"));

    // Same for reset().
    {
        auto ref = makeMethod("reset");
        ASSERT_TRUE(hasRef("reset_self"));
        ASSERT_TRUE(hasRef("reset_fn"));
        ref.reset();
        ASSERT_FALSE(ref.isAlive());
        ASSERT_FALSE(hasRef("reset_self"));
        ASSERT_FALSE(hasRef("reset_fn"));
    }

    // Same for assigning an empty reference.
    {
        auto ref = makeMethod("assign_default");
        ASSERT_TRUE(hasRef("assign_default_self"));
        ASSERT_TRUE(hasRef("assign_default_fn"));
        ref = LuaMethodRef{};
        ASSERT_FALSE(ref.isAlive());
        ASSERT_FALSE(hasRef("assign_default_self"));
        ASSERT_FALSE(hasRef("assign_default_fn"));
    }

    // Assigning references from different plugins (changing the inner weak ref).
    {
        auto *plugin2 = app.loadPlugin("plugin2");
        auto weak2 = plugin2->weakRef();
        std::optional state2 = plugin2->state();
        state2->safe_script(R"(
            tbl = {}
            function tbl:other() end
        )");

        LuaMethodRef expiredFromPlugin2(weak2, (*state2)["tbl"]["other"],
                                        (*state2)["tbl"]);
        ASSERT_TRUE(expiredFromPlugin2.isAlive());
        state2.reset();
        app.removePlugin("plugin2");
        ASSERT_FALSE(expiredFromPlugin2.isAlive());

        auto live = makeMethod("assign_expired");
        ASSERT_TRUE(hasRef("assign_expired_self"));
        ASSERT_TRUE(hasRef("assign_expired_fn"));
        live = expiredFromPlugin2;
        ASSERT_FALSE(live.isAlive());
        ASSERT_FALSE(hasRef("assign_expired_self"));
        ASSERT_FALSE(hasRef("assign_expired_fn"));

        auto live2 = makeMethod("expired_to_live");
        expiredFromPlugin2 = live2;
        ASSERT_TRUE(expiredFromPlugin2.isAlive());
        ASSERT_EQ(expiredFromPlugin2.tryCall<bool>({}), true);
        live2.reset();
        ASSERT_TRUE(hasRef("expired_to_live_self"));
        ASSERT_TRUE(hasRef("expired_to_live_fn"));
        expiredFromPlugin2.reset();
        ASSERT_FALSE(hasRef("expired_to_live_self"));
        ASSERT_FALSE(hasRef("expired_to_live_fn"));
    }

    state1.reset();
}

}  // namespace chatterino::lua
