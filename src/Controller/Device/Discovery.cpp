#include "Discovery.hpp"

#include "../Types.hpp"

#include <cassert>
#include <algorithm>

#include "../Transport/Hid.hpp"

namespace Controller
{
  namespace
  {
    constexpr clock::duration fallback_interval {std::chrono::seconds (5)};

    constexpr uint8_t subtype_wheel {0x02};
    constexpr uint8_t subtype_arcade_stick {0x03};
    constexpr uint8_t subtype_flight_stick {0x04};
    constexpr uint8_t subtype_dance_pad {0x05};
    constexpr uint8_t subtype_guitar {0x06};
    constexpr uint8_t subtype_guitar_alternate {0x07};
    constexpr uint8_t subtype_drum_kit {0x08};
    constexpr uint8_t subtype_guitar_bass {0x0B};

    bool
    maps_onto_a_gamepad (uint8_t subtype) noexcept
    {
      switch (subtype)
      {
        case subtype_wheel:
        case subtype_arcade_stick:
        case subtype_flight_stick:
        case subtype_dance_pad:
        case subtype_guitar:
        case subtype_guitar_alternate:
        case subtype_guitar_bass:
        case subtype_drum_kit:
          return false;

        default:
          return true;
      }
    }
  }

  namespace
  {
    constexpr capabilities dualsense_capabilities {
      capability::gyroscope |
      capability::accelerometer |
      capability::touchpad |
      capability::battery |
      capability::microphone_button |
      capability::rumble |
      capability::haptics |
      capability::adaptive_triggers |
      capability::light_bar |
      capability::player_leds};

    capabilities
    capabilities_for (family f) noexcept
    {
      switch (f)
      {
        case family::xbox:
          return capabilities (capability::rumble);

        case family::dualshock4:
          return capability::gyroscope |
                 capability::accelerometer |
                 capability::touchpad |
                 capability::battery |
                 capability::rumble |
                 capability::light_bar;

        case family::dualsense:
          return dualsense_capabilities;

        case family::dualsense_edge:
          return dualsense_capabilities | capability::back_buttons;

        case family::unknown:
          break;
      }

      return capabilities ();
    }
  }

  discovery::
  discovery (const context& ctx,
             registry& r,
             const transport::xinput_module& x)
    : ctx_ (ctx),
      registry_ (r),
      xinput_ (x),
      notifier_ (ctx),
      thread_ ([this] (std::stop_token t) {run (std::move (t));})
  {
  }

  void
  discovery::
  scan ()
  {
    const bool changed (notifier_.consume ());
    const timestamp now (clock::now ());

    if (!changed && scanned_ &&
        (!notifier_.failed () || now - last_scan_ < fallback_interval))
      return;

    last_scan_ = now;
    scanned_ = true;

    pending_.store (true, std::memory_order_release);
    pending_.notify_one ();
  }

  void
  discovery::
  run (std::stop_token stop) noexcept
  {
    const std::stop_callback wake (stop, [this] () noexcept
    {
      pending_.store (true, std::memory_order_release);
      pending_.notify_one ();
    });

    while (!stop.stop_requested ())
    {
      pending_.wait (false, std::memory_order_acquire);

      // Reset the flag before we scan. That way, if something changes while
      // we are at it, we will simply scan again.
      //
      // Note that this may also reset the flag that was set to stop us, so
      // only check for that afterwards. And it has to be an exchange rather
      // than a plain store, so that we are guaranteed to see the stop request
      // whose flag we have just eaten. Otherwise we could end up doing one
      // more full scan before noticing, which is not what you want on exit.
      //
      pending_.exchange (false, std::memory_order_acq_rel);

      if (stop.stop_requested ())
        return;

      try
      {
        scan_now ();
      }
      catch (const std::exception& e)
      {
        ctx_.report (severity::warning, facility::discovery,
                     errc::transport_failure,
                     std::string ("device scan failed: ") + e.what ());
      }
    }
  }

  void
  discovery::
  scan_now ()
  {
    std::vector<transport_binding> seen;
    seen.reserve (user_index::count + 4);

    scan_xinput (seen);
    scan_hid (seen);

    retire_unseen (seen);
  }

  void
  discovery::
  scan_xinput (std::vector<transport_binding>& seen)
  {
    if (!xinput_.loaded ())
      return;

    for (uint8_t i (0); i < user_index::count; ++i)
    {
      XINPUT_STATE state {};

      if (xinput_.get_state (i, state) != ERROR_SUCCESS)
        continue;

      XINPUT_CAPABILITIES caps {};

      if (xinput_.get_capabilities (i, 0, caps) == ERROR_SUCCESS &&
          !maps_onto_a_gamepad (caps.SubType))
        continue;

      const user_index slot (i);

      registry_.add (device_identity {family::xbox, std::nullopt, std::nullopt, std::nullopt},
                     transport_kind::xinput,
                     connection::unknown,
                     capabilities_for (family::xbox),
                     xinput_binding {slot});

      seen.push_back (xinput_binding {slot});
    }
  }

  void
  discovery::
  scan_hid (std::vector<transport_binding>& seen)
  {
    std::vector<std::wstring> unbound;

    for (transport::hid_enumeration_entry& e: transport::enumerate (ctx_))
    {
      const family f (classify (e.attributes.vendor, e.attributes.product));

      assert (f != family::unknown);

      if (e.link == connection::unknown)
      {
        if (std::ranges::find (unbound_, e.path) == unbound_.end ())
          ctx_.report (severity::warning, facility::discovery,
                       errc::ambiguous_identity,
                       std::string ("HID device ") +
                       to_string (f) +
                       " reports an input report of " +
                       std::to_string (e.input_report_length) +
                       " bytes; the drivers decode 64-byte (USB) and 78-byte "
                       "(Bluetooth) framing, so no driver is bound");

        unbound.push_back (std::move (e.path));
        continue;
      }

      registry_.add (device_identity {f,
                                      e.attributes.vendor,
                                      e.attributes.product,
                                      e.attributes.version},
                     transport_kind::hid,
                     e.link,
                     capabilities_for (f),
                     hid_binding {e.path});

      seen.push_back (hid_binding {std::move (e.path)});
    }

    unbound_ = std::move (unbound);
  }

  void
  discovery::
  retire_unseen (const std::vector<transport_binding>& seen)
  {
    std::vector<device_id> departed;

    registry_.for_each ([&seen, &departed] (const device_connection& d)
    {
      const bool present (
        std::ranges::any_of (seen,
                             [&d] (const transport_binding& b)
                             {
                               return same_binding (d.binding, b);
                             }));

      if (!present)
        departed.push_back (d.id);
    });

    for (device_id id: departed)
      registry_.remove (id);
  }
}
