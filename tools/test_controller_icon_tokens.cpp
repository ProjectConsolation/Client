#include "../src/component/gamepad/controller/mapping/icon_text.hpp"
#include <cassert>
#include <cstring>
#include <string>

int main()
{
    namespace icons = gamepad::unstable::controller::mapping::icon_text;
    assert(icons::override_index("auto") == -1);
    assert(icons::override_index("XbOx") == 0);
    assert(icons::override_index("PS3") == 1);
    assert(icons::override_index("ps3junk") == -1);
    for (std::size_t i = 0; i < icons::count; ++i)
    {
        const auto* token = icons::tokens[i].data();
        assert(std::strlen(token) == icons::token_size);
        assert(icons::decode(token) == static_cast<int>(i));
        assert(icons::is_binding_token(token));
        assert(!icons::is_binding_token(std::string(token) + " SELECT"));
        assert(!icons::is_binding_token(std::string("Press ") + token));
        for (std::size_t n = 0; n < icons::token_size; ++n)
        {
            assert(icons::decode(std::string_view(token, n)) == -1);
            assert(!icons::is_binding_token(std::string_view(token, n)));
        }
        std::string malformed(token);
        malformed[7] = '!';
        assert(icons::decode(malformed) == -1);
        assert(!icons::is_binding_token(malformed));
        malformed = token;
        malformed[4] = 'X';
        assert(icons::decode(malformed) == -1);
    }
    assert(!icons::is_binding_token(""));
    assert(!icons::is_binding_token("KEY_ENTER"));
    assert(icons::advance(32) == 32);
    assert(icons::advance(24) == 24);
}
