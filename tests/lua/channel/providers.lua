-- SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
--
-- SPDX-License-Identifier: CC0-1.0

local json = require("chatterino.json")

---@type c2test.OwnedChannel[]
local _owned_channels = {}

---@param tbl table
---@return c2test.OwnedChannel
local function from_split_table(tbl)
    local c = c2test.OwnedChannel.from_split_table(tbl)
    table.insert(_owned_channels, c)
    return c
end

---@param provider string
---@param tbl table
---@return c2test.OwnedChannel
local function from_dialog(provider, tbl)
    local c = c2test.OwnedChannel.get_or_create_from_dialog(provider, tbl)
    table.insert(_owned_channels, c)
    return c
end

local function assert_deep_eq(lhs, rhs)
    if type(lhs) == "table" then
        if type(rhs) ~= "table" then
            error("lhs: " .. type(lhs) .. " ~= rhs: " .. type(rhs))
        end
        for key_l, val_l in pairs(lhs) do
            assert_deep_eq(val_l, rhs[key_l])
        end
        for key_r, _ in pairs(rhs) do
            if lhs[key_r] == nil then
                error(tostring(key_r) .. " was in `rhs` but not in `lhs`")
            end
        end
        return
    end

    if lhs ~= rhs then
        error("lhs: " .. tostring(lhs) .. " ~= rhs: " .. tostring(rhs))
    end
end

---@class CallSink
---@field _calls table<any>
local CallSink = {}
CallSink.__index = CallSink
function CallSink.new()
    return setmetatable({ _calls = {} }, CallSink)
end
---@param args any
function CallSink:push(args)
    table.insert(self._calls, args)
end
function CallSink:assert_one_with(cb)
    assert_deep_eq(#self._calls, 1)
    cb(self._calls[1])
    table.remove(self._calls)
end
function CallSink:assert_one(...)
    local args = { ... }
    self:assert_one_with(function(it)
        assert_deep_eq(it, args)
    end)
end
function CallSink:assert_empty()
    assert_deep_eq(#self._calls, 0)
end
---@generic T
---@param inner? T
---@return T
function CallSink:wrap(inner)
    return function(...)
        local args = { ... }
        self:push(args)
        if inner ~= nil then
            return inner(...)
        else
            return nil
        end
    end
end

local tests = {
    basic = function()
        local before_owned = from_split_table({
            data = {
                type = "plugin",
                name = "testing-before",
                pluginID = "test",
                providerID = "test-provider",
                arguments = {
                    name = "dont-use-me",
                },
            },
        })
        assert(before_owned:channel():get_type() == c2.ChannelType.Plugin)

        local get_name_called = false
        local create_called = nil
        local destroy_called = nil
        c2.register_channel_provider({
            id = "test-provider",
            display_name = "display name",
            description = "just testing",
            arguments = {
                {
                    id = "name",
                    display_name = "Channel Name",
                    kind = "text",
                },
            },
            callbacks = {
                get_name = function(...)
                    get_name_called = true
                    error("should not be called")
                end,
                create = function(channel, args)
                    assert(create_called == nil)
                    create_called = { channel = channel, args = args }
                    local cc = { chan = channel, name = channel:get_name() }

                    function cc:on_send_message(msg)
                        self.chan:add_system_message(msg)
                    end
                    function cc:on_destroyed()
                        assert(destroy_called == nil)
                        destroy_called = cc.name
                    end

                    return cc
                end,
            },
        })

        assert(create_called ~= nil)
        assert(create_called.channel == before_owned:channel())
        assert_deep_eq(create_called.args, { arguments = { name = "dont-use-me" } })
        create_called = nil
        assert(before_owned:channel():get_name() == "testing-before")

        assert(before_owned:channel():count_messages() == 0)
        before_owned:channel():send_message("testing")
        assert(before_owned:channel():count_messages() == 1)
        assert(before_owned:channel():last_message().message_text == "testing")

        local after_owned = from_split_table({
            data = {
                type = "plugin",
                name = "testing-after",
                pluginID = "test",
                providerID = "test-provider",
                arguments = {
                    name = "not-used",
                },
            },
        })
        assert(after_owned:channel():get_name() == "testing-after")
        assert(create_called ~= nil)
        assert(create_called.channel ~= before_owned:channel())
        assert(create_called.channel == after_owned:channel())
        assert_deep_eq(create_called.args, { arguments = { name = "not-used" } })
        create_called = nil

        assert_deep_eq(before_owned:to_split_table().data, {
            type = "plugin",
            name = "testing-before",
            pluginID = "test",
            providerID = "test-provider",
            arguments = {
                name = "dont-use-me",
            },
        })
        assert_deep_eq(after_owned:to_split_table().data, {
            type = "plugin",
            name = "testing-after",
            pluginID = "test",
            providerID = "test-provider",
            arguments = {
                name = "not-used",
            },
        })

        assert(destroy_called == nil)
        before_owned:clear()
        assert(destroy_called ~= nil)
        destroy_called = nil

        assert(not get_name_called)
    end,

    same_channel = function()
        local chan1 = from_split_table({
            data = {
                type = "plugin",
                name = "chan1",
                pluginID = "test",
                providerID = "test-provider",
                arguments = {
                    name = "arg1",
                },
            },
        })
        assert(chan1:channel():get_type() == c2.ChannelType.Plugin)

        -- Different arguments, but should be deduplicated based on the name.
        local chan2 = from_split_table({
            data = {
                type = "plugin",
                name = "chan1",
                pluginID = "test",
                providerID = "test-provider",
                arguments = {
                    name = "arg2",
                },
            },
        })
        assert(chan2:channel():get_type() == c2.ChannelType.Plugin)
        assert(chan1:channel() == chan2:channel())

        c2.register_channel_provider({
            id = "test-provider",
            display_name = "display name",
            description = "just testing",
            arguments = {
                {
                    id = "name",
                    display_name = "Channel Name",
                    kind = "text",
                },
            },
            callbacks = {
                get_name = function(...)
                    error("don't call me")
                end,
                create = function(...)
                    return {}
                end,
            },
        })

        local chan3 = from_split_table({
            data = {
                type = "plugin",
                name = "chan1",
                pluginID = "test",
                providerID = "test-provider",
                arguments = {
                    name = "arg3",
                },
            },
        })
        assert(chan3:channel():get_type() == c2.ChannelType.Plugin)
        assert(chan1:channel() == chan3:channel())

        -- Different provider.
        local chan4 = from_split_table({
            data = {
                type = "plugin",
                name = "chan1",
                pluginID = "test",
                providerID = "test-provider2",
                arguments = {
                    name = "arg1",
                },
            },
        })
        assert(chan4:channel():get_type() == c2.ChannelType.Plugin)
        assert(chan4:channel() ~= chan1:channel())

        -- Different plugin.
        local chan5 = from_split_table({
            data = {
                type = "plugin",
                name = "chan1",
                pluginID = "test2",
                providerID = "test-provider",
                arguments = {
                    name = "arg1",
                },
            },
        })
        assert(chan5:channel():get_type() == c2.ChannelType.Plugin)
        assert(chan5:channel() ~= chan1:channel())
        assert(chan5:channel() ~= chan4:channel())
    end,

    -- Check that creating channels from the dialog works.
    dialog = function()
        local get_name_calls = CallSink.new()
        local create_calls = CallSink.new()
        local on_msg_calls = CallSink.new()
        local on_destroyed_calls = CallSink.new()
        c2.register_channel_provider({
            id = "test-provider",
            display_name = "display name",
            arguments = {
                {
                    id = "name",
                    display_name = "Channel Name",
                    kind = "text",
                },
                {
                    id = "other",
                    display_name = "Something else",
                    kind = "text",
                },
            },
            callbacks = {
                get_name = get_name_calls:wrap(function(args)
                    return args.name
                end),
                create = create_calls:wrap(function(...)
                    return {
                        on_send_message = on_msg_calls:wrap(),
                        on_destroyed = on_destroyed_calls:wrap(),
                    }
                end),
            },
        })

        get_name_calls:assert_empty()
        create_calls:assert_empty()
        on_msg_calls:assert_empty()
        on_destroyed_calls:assert_empty()

        local ch = from_dialog("test-provider", { name = "foobar", other = "a" })
        assert_deep_eq(ch:channel():get_type(), c2.ChannelType.Plugin)
        get_name_calls:assert_one({ name = "foobar", other = "a" })
        create_calls:assert_one_with(function(args)
            assert_deep_eq(#args, 2)
            assert(args[1] == ch:channel())
            assert_deep_eq(args[2], {
                arguments = { name = "foobar", other = "a" },
            })
        end)
        ch:channel():send_message("abc")
        on_msg_calls:assert_one_with(function(args)
            assert_deep_eq(#args, 2)
            assert_deep_eq(args[2], "abc")
        end)

        local ch2 = from_dialog("test-provider", { name = "foobar", other = "a" })
        assert(ch:channel() == ch2:channel())
        get_name_calls:assert_one({ name = "foobar", other = "a" })
        create_calls:assert_empty()

        local ch3 = from_dialog("test-provider", { name = "foobar", other = "b" })
        assert(ch:channel() == ch3:channel())
        get_name_calls:assert_one({ name = "foobar", other = "b" })
        create_calls:assert_empty()

        local ch4 = from_dialog("test-provider", { name = "foobaz", other = "a" })
        assert(ch:channel() ~= ch4:channel())
        get_name_calls:assert_one({ name = "foobaz", other = "a" })
        create_calls:assert_one_with(function(args)
            assert_deep_eq(#args, 2)
            assert(args[1] == ch4:channel())
            assert_deep_eq(args[2], {
                arguments = { name = "foobaz", other = "a" },
            })
        end)
    end,

    -- Check that channels are successfully adopted after a provider is re-added.
    adopt_after_provider_change = function()
        local get_name_calls = CallSink.new()
        local create_calls = CallSink.new()
        local on_msg_calls = CallSink.new()
        local on_destroyed_calls = CallSink.new()
        c2.register_channel_provider({
            id = "test-provider",
            display_name = "display name",
            arguments = {
                {
                    id = "name",
                    display_name = "Channel Name",
                    kind = "text",
                },
                {
                    id = "other",
                    display_name = "Something else",
                    kind = "text",
                },
            },
            callbacks = {
                get_name = get_name_calls:wrap(function(args)
                    return args.name
                end),
                create = create_calls:wrap(function(...)
                    return {
                        on_send_message = on_msg_calls:wrap(),
                        on_destroyed = on_destroyed_calls:wrap(),
                    }
                end),
            },
        })

        get_name_calls:assert_empty()
        create_calls:assert_empty()
        on_msg_calls:assert_empty()
        on_destroyed_calls:assert_empty()

        local ch = from_dialog("test-provider", { name = "foobar", other = "a" })
        assert_deep_eq(ch:channel():get_type(), c2.ChannelType.Plugin)
        get_name_calls:assert_one({ name = "foobar", other = "a" })
        create_calls:assert_one_with(function(args)
            assert_deep_eq(#args, 2)
            assert(args[1] == ch:channel())
            assert_deep_eq(args[2], {
                arguments = { name = "foobar", other = "a" },
            })
        end)

        local ch2 = from_dialog("test-provider", { name = "foobaz" })
        get_name_calls:assert_one_with(function() end)
        create_calls:assert_one_with(function() end)

        c2test.clear_channel_providers()

        ch:channel():send_message("nope")
        ch2:channel():send_message("nope2")
        local ch2_chan = ch2:channel()
        ch2:clear()
        assert(not ch2_chan:is_valid())

        local get_name_calls2 = CallSink.new()
        local create_calls2 = CallSink.new()
        local on_msg_calls2 = CallSink.new()
        local on_destroyed_calls2 = CallSink.new()

        c2.register_channel_provider({
            id = "test-provider",
            display_name = "display name",
            arguments = {
                {
                    id = "name",
                    display_name = "Channel Name",
                    kind = "text",
                },
            },
            callbacks = {
                get_name = get_name_calls2:wrap(function(args)
                    return args.name
                end),
                create = create_calls2:wrap(function(...)
                    return {
                        on_send_message = on_msg_calls2:wrap(),
                        on_destroyed = on_destroyed_calls2:wrap(),
                    }
                end),
            },
        })

        get_name_calls2:assert_empty()
        create_calls2:assert_one(ch:channel(), { arguments = { name = "foobar", other = "a" } })

        get_name_calls:assert_empty()
        create_calls:assert_empty()
        on_msg_calls:assert_empty()
        on_destroyed_calls:assert_empty()
    end,

    -- Check that erroring callbacks cause an empty channel to be created.
    dialog_erroring = function()
        local get_name_calls = CallSink.new()
        local create_calls = CallSink.new()
        c2.register_channel_provider({
            id = "test-provider",
            display_name = "display name",
            arguments = {
                {
                    id = "name",
                    display_name = "Channel Name",
                    kind = "text",
                },
            },
            callbacks = {
                get_name = get_name_calls:wrap(function(args)
                    if args.name == "nope" then
                        error("nooo I can't do that")
                    end
                    return args.name
                end),
                create = create_calls:wrap(function(...)
                    error("I am not ready yet")
                end),
            },
        })

        get_name_calls:assert_empty()
        create_calls:assert_empty()

        local ch = from_dialog("test-provider", { name = "nope" })
        assert_deep_eq(ch:channel():get_type(), c2.ChannelType.None)
        get_name_calls:assert_one({ name = "nope" })
        create_calls:assert_empty()

        local ch2 = from_dialog("test-provider", { name = "yes" })
        assert_deep_eq(ch2:channel():get_type(), c2.ChannelType.None)
        get_name_calls:assert_one({ name = "yes" })
        create_calls:assert_one_with(function(args)
            assert_deep_eq(#args, 2)
            assert(not args[1]:is_valid())
            assert_deep_eq(args[2], { arguments = { name = "yes" } })
        end)
    end,

    -- Check that empty callbacks don't cause issues.
    empty_callbacks = function()
        c2.register_channel_provider({
            id = "test-provider",
            display_name = "display name",
            arguments = {
                {
                    id = "name",
                    display_name = "Channel Name",
                    kind = "text",
                },
            },
            callbacks = {
                get_name = function(args)
                    return args.name
                end,
                create = function(...)
                    return {}
                end,
            },
        })
        local ch = from_dialog("test-provider", { name = "testing" })
        assert_deep_eq(ch:channel():get_type(), c2.ChannelType.Plugin)
        assert_deep_eq(ch:channel():count_messages(), 0)
        ch:channel():send_message("abc")
        assert_deep_eq(ch:channel():count_messages(), 0)
        ch:clear() -- Should try to call on_destroyed.
    end,
}

for name, fn in pairs(tests) do
    local ok, res = xpcall(fn, debug.traceback)

    for i, chan in pairs(_owned_channels) do
        chan:clear()
    end
    _owned_channels = {}
    c2test.clear_channel_providers()

    if not ok then
        error(name .. " failed: " .. res)
    end
end

-- Tell the language server about our globals.
---@diagnostic disable-next-line: unused-local
local function _meta()
    ---@diagnostic disable-next-line: lowercase-global
    c2test = {}
    ---@class c2test.OwnedChannel
    c2test.OwnedChannel = {}

    ---@param tbl table
    ---@return c2test.OwnedChannel
    function c2test.OwnedChannel.from_split_table(tbl)
        return {}
    end
    ---@param provider string
    ---@param tbl table
    ---@return c2test.OwnedChannel
    function c2test.OwnedChannel.get_or_create_from_dialog(provider, tbl)
        return {}
    end
    ---@return table
    function c2test.OwnedChannel:to_split_table()
        return {}
    end
    ---@return c2.Channel
    function c2test.OwnedChannel:channel()
        return {}
    end
    function c2test.OwnedChannel:clear() end
end
