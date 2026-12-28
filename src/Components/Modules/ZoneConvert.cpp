#include <zlib.h>

#include "ZoneConvert.hpp"

#include "../../Sentry/Report.hpp"

using namespace std;

namespace zone
{
  namespace fs = std::filesystem;

  // Diagnostics.
  //
  namespace
  {
    const char* const log_file ("zone-conversion.log");

    void
    log (const string& m)
    {
      // Note that OutputDebugStringA does not give us the usual line
      // handling of a stream, hence the separate newline.
      //
      OutputDebugStringA (m.c_str ());
      OutputDebugStringA ("\n");

      ofstream os (log_file, ios::app);

      if (os.is_open ())
        os << m << '\n';
    }

    template <typename A0, typename... A>
    void
    log (const string_view& f, A0&& a0, A&&... a)
    {
      log (vformat (f, make_format_args (a0, a...)));
    }

    [[noreturn]] void
    fail (const string& m)
    {
      log (m);

      MessageBoxA (nullptr, m.c_str (), "IW4x", MB_ICONERROR | MB_OK);

      ExitProcess (1);
    }

    // As above but wait for the thread before exiting, since what it does
    // (such as writing a report) shouldn't be cut short. Note that we show
    // the message first so that the player doesn't wait on it for nothing.
    //
    [[noreturn]] void
    fail (const string& m, jthread& t)
    {
      log (m);

      MessageBoxA (nullptr, m.c_str (), "IW4x", MB_ICONERROR | MB_OK);

      t.join ();

      ExitProcess (1);
    }

    template <typename A0, typename... A>
    [[noreturn]] void
    fail (const string_view& f, A0&& a0, A&&... a)
    {
      fail (vformat (f, make_format_args (a0, a...)));
    }
  }

  // Layout.
  //
  namespace
  {
    // The game keeps its fastfiles under zone. The x64 game reads the stock
    // ones in place, which leaves IW4x's own fastfiles. These are in the x86
    // layout under zone/iw4x/x86, where the x86 game reads them, and we put
    // the converted copy under zone/iw4x/stage.
    //
    // Why not zone/iw4x/x64? For now that's where our mm variant keeps its
    // fastfiles (and main/iw4x/x64 its loose files, which is why BASEGAME is
    // main/iw4x/stage), though once it moves elsewhere (zone/iw4x/mm, say),
    // we can probably take both over. Note also that we leave zone/iw4x/x86
    // and main/iw4x/x86 as they are, so that a player can go back to the x86
    // game (say, while we fix something on x64 that keeps them from moving
    // over).
    //
    // Note that on x86 we convert the other way around, writing x86 copies
    // of the stock fastfiles under zone/iw4x/x86.
    //
    const fs::path zone_root ("zone");
    const fs::path source_root ("zone/iw4x/x86");
    const fs::path converted_root ("zone/iw4x/stage");

    // A converted copy is only as good as the conversion that made it.
    // Suppose we change how we convert (say, Unlinker starts embedding
    // something it used to leave out). Then the copies already there are
    // wrong even though stale() is happy with them. So we keep the revision
    // of the conversion next to the copies and convert everything again
    // once it falls behind. Copies from before we kept one are revision 0.
    //
    // Bump the revision with every such change:
    //
    // 1  Unlinker embeds the external model surfaces of IW4x's map packs.
    //
    const fs::path revision_file (converted_root / "revision");
    const unsigned int conversion_revision (1);

    // The loose IW4x files are a little different. The game loads these from
    // fs_basegame, which we point at BASEGAME. The x86 game reads them from
    // main/iw4x/x86, and older installations still have them in
    // BASEGAME_LEGACY. None of them depends on the word size, as far as we
    // can tell, so we simply copy what the other two locations have.
    //
    const fs::path basegame_root (BASEGAME);
    const fs::path source_basegame_root ("main/iw4x/x86");
    const fs::path legacy_basegame_root (BASEGAME_LEGACY);
  }

  // The fastfiles.
  //
  namespace
  {
    // There are two fastfile layouts that we care about. x64 is the layout
    // the game reads and the one shipped by recent Steam installations. x86
    // is the layout of IW4x's own fastfiles, which is, of course, what we are
    // looking for here, since those are the files that have to go through
    // the converter.
    //
    enum class arch {x86, x64};

    // Before the actual deflate stream there is a small fastfile
    // header. All variants start with an eight byte magic followed by
    // the zone version and the rest of the preamble. The signed
    // variants then have two 0x2000 byte authentication blocks before
    // we finally get to the compressed zone.
    //
    // Keep the payload offset with the magic. There are only three
    // variants we understand and this saves having to rediscover later
    // whether a particular magic is one of the signed ones.
    //
    const size_t preamble_size (8 + 4 + 1 + 8);
    const size_t authed_size (0x2000);
    const int zone_version (276);
    const int alpha_version_first (316);
    const int alpha_version_last (360);

    struct magic_type
    {
      const char* id;      // Eight characters, compared without a terminator.
      size_t      payload; // Where the deflate stream starts.
    };

    const magic_type magics[] = {
      {"IWffu100", preamble_size},
      {"IWff0100", preamble_size + 2 * authed_size},
      {"ABff0100", preamble_size + 2 * authed_size} // OAT
    };

    // Now, we don't actually have to inflate the whole zone to tell the
    // two layouts apart. Near the beginning is the size header followed
    // by the asset lists and the latter contain pointers. This gives us
    // a fairly convenient word size tell.
    //
    // More precisely, an asset list starts with a 32-bit count followed
    // by a pointer. In the x64 layout the pointer has to be aligned to
    // eight bytes, leaving four bytes of padding after the count, and
    // is itself eight bytes wide. In the x86 layout the four byte
    // pointer follows the count directly. So if we inflate far enough
    // to get the first couple of lists, we should have everything
    // needed to distinguish the two.
    //
    // The size header happens to be 40 bytes in both cases. After that
    // we want 32 bytes, enough to look at two lists as x64 records.
    // Perhaps we could get away with less, but checking two of them
    // makes an accidental match much less likely and still leaves us
    // inflating next to nothing.
    //
    const size_t size_header_size (40);
    const size_t asset_lists_size (32);
    const size_t wanted_size (size_header_size + asset_lists_size);

    // A zone builder puts a rawfile by the zone's name into every fastfile it
    // writes, so a fastfile with nothing else in it, and nothing in that
    // rawfile, is an empty one. To tell we need a few more bytes: up to the
    // rawfile's length (see probe()).
    //
    const size_t empty_size (size_header_size + 36);

    // Determine which of the two layouts a fastfile uses.
    //
    // Be conservative here. This is called on files we discover in the
    // installation and a file that merely looks vaguely like a fastfile
    // should not suddenly become a conversion candidate. So nullopt
    // means that we could not establish that this is one of the
    // fastfiles we understand. The caller can then decide whether that
    // matters in its particular walk.
    //
    // If empty is not NULL, then also say whether the fastfile has nothing in
    // it. We can only tell for a fastfile whose stream we look into, so false
    // also means that we don't know.
    //
    optional<arch>
    probe (const fs::path& f, bool* empty = nullptr)
    {
      if (empty != nullptr)
        *empty = false;

      ifstream is (f, ios::binary);

      if (!is.is_open ())
        return nullopt;

      // Start with the fixed part that all the supported variants have in
      // common. A short read means there isn't enough here to be one of
      // them, so bail out before trying to interpret anything in the
      // buffer.
      //
      uint8_t h[preamble_size] {};
      is.read (reinterpret_cast<char*> (h), sizeof (h));

      if (is.gcount () != static_cast<streamsize> (sizeof (h)))
        return nullopt;

      // Older IW4x versions wrote their fastfiles with an IW4x magic and
      // format version (see outdated()). The fastfiles that the last such
      // version wrote still turn up in mods and user maps, and they too only
      // ever existed for x86. Their stream is in IW4x's format, so again the
      // header is the only thing that we can go by, and the converter reads
      // them as they are.
      //
      // Note that this holds for IW4x's fastfiles too, should one of them
      // still have such a header. IW4 can't load it as it is, so it gets
      // converted like the rest (see plan_conversion()).
      //
      uint32_t w[2];
      memcpy (w, h, sizeof (w));

      if (w[0] == XFILE_HEADER_IW4X && w[1] == XFILE_VERSION_IW4X)
        return arch::x86;

      // The zone version is at the same place for all three magics. We
      // only know the layout used by this version, so accepting another
      // one and applying the pointer test below would mostly be
      // guesswork.
      //
      int v;
      memcpy (&v, h + 8, sizeof (v));

      // Pre-release zones (some of the IW4x DLC maps) have their own
      // versions and are always signed. We can't run the pointer test on
      // them since, from 319 on, their stream is encrypted. But they only
      // ever existed for the x86 game, so the header alone is enough to
      // tell that they need converting. The converter then reads them in
      // their old layouts.
      //
      if (v >= alpha_version_first && v <= alpha_version_last)
      {
        if (memcmp (h, "IWff0100", 8) != 0)
          return nullopt;

        return arch::x86;
      }

      if (v != zone_version)
        return nullopt;

      // Identify the wrapper and, as a side effect, obtain the place
      // where its deflate stream starts. In particular the signed
      // variants have their authentication data in between, so using
      // preamble_size for every file would make us feed that data to
      // zlib.
      //
      const magic_type* m (nullptr);

      for (const magic_type& c: magics)
      {
        if (memcmp (h, c.id, 8) == 0)
        {
          m = &c;
          break;
        }
      }

      if (m == nullptr)
        return nullopt;

      // Inflate just enough of the stream for the caller to inspect its
      // prefix.
      //
      // We still need some compressed input to get there, of course.
      // 64K is ample for the beginning of the zones we understand. If
      // it somehow isn't, then failing the probe seems preferable to
      // turning what should be a cheap test into a progressively larger
      // read of the fastfile.
      //
      // Note that reaching the end of the output buffer is perfectly
      // normal. In fact that is the usual case since we intentionally
      // ask zlib for only a small prefix. Reaching the end of the
      // deflate stream is fine as well. A short output is left for the
      // caller to deal with since the helper itself doesn't know how
      // much structure the caller needs.
      //
      auto inflate_head = [&is] (size_t o, size_t n) -> optional<string>
      {
        const size_t limit (0x10000);

        // Reset the stream state before repositioning it. There should
        // normally be nothing interesting set at this point, but
        // keeping the helper independent of the preceding reads is
        // cheap enough.
        //
        is.clear ();
        is.seekg (static_cast<streamoff> (o));

        if (!is)
          return nullopt;

        // Read at most limit bytes. A fastfile can of course have
        // considerably more compressed data after this, though none of
        // it is relevant to the probe.
        //
        string in (limit, '\0');
        is.read (in.data (), static_cast<streamsize> (in.size ()));
        in.resize (static_cast<size_t> (is.gcount ()));

        if (in.empty ())
          return nullopt;

        z_stream z {};

        if (inflateInit (&z) != Z_OK)
          return nullopt;

        string out (n, '\0');
        z.next_in = reinterpret_cast<Bytef*> (in.data ());
        z.avail_in = static_cast<uInt> (in.size ());
        z.next_out = reinterpret_cast<Bytef*> (out.data ());
        z.avail_out = static_cast<uInt> (out.size ());

        int r (inflate (&z, Z_NO_FLUSH));
        size_t got (out.size () - z.avail_out);
        inflateEnd (&z);

        // Z_OK normally means our output buffer filled before the
        // stream ended. Z_STREAM_END means the stream itself ended
        // first. Both give us useful output. Anything else means we
        // cannot safely make the layout guess.
        //
        if (r != Z_OK && r != Z_STREAM_END)
          return nullopt;

        out.resize (got);
        return out;
      };

      optional<string> p (inflate_head (m->payload, empty_size));

      // We need the complete size header and both list records for the
      // test below. A valid deflate prefix that stops earlier is still
      // of no use to us, so treat it the same as any other failed
      // probe.
      //
      if (!p || p->size () < wanted_size)
        return nullopt;

      const uint8_t* l (reinterpret_cast<const uint8_t*> (p->data ()) +
                        size_header_size);

      // We only need the counts to make sense of the pointers below.
      // Read them separately since, at this point, we don't yet know
      // which asset-list layout we are looking at.
      //
      auto count = [] (const uint8_t* at)
      {
        uint32_t r;
        memcpy (&r, at, sizeof (r));
        return r;
      };

      // In the x64 layout the count is followed by four bytes of
      // padding before the pointer. So one fairly good indication that
      // we have such a layout is that these bytes are all zero.
      //
      // Of course, four zero bytes on their own don't tell us much. We
      // will use this together with what the pointer ought to contain
      // below.
      //
      auto blank = [] (const uint8_t* at, size_t n)
      {
        return ranges::all_of (views::counted (at, static_cast<ptrdiff_t> (n)),
                               [] (uint8_t b)
        {
          return b == 0;
        });
      };

      // The other useful property is the value of the pointer itself.
      // At this stage the zone hasn't been linked yet, so an empty list
      // has a null pointer and a non-empty one refers to the following
      // stream with -1 or -2.
      //
      // Now, if we read such a pointer as 64 bits, these values still
      // look like 0, -1, and -2 only if the pointer really is 64 bits
      // wide. For an x86 list the upper half will actually be the next
      // four bytes in the stream and should normally spoil the value.
      // This gives us a convenient way of telling the two layouts apart
      // without having to understand anything beyond these first asset
      // lists.
      //
      auto stream = [] (uint32_t n, const uint8_t* at)
      {
        uint64_t v;
        memcpy (&v, at, sizeof (v));

        const uint64_t follows (~uint64_t (0));

        return n == 0 ? v == 0 : v == follows || v == follows - 1;
      };

      // Finally, do this for two lists. One could perhaps look like an
      // x64 list by accident, especially with all the zeroes that tend
      // to occur here. Two consecutive lists having both the padding
      // and pointer values we expect is a considerably better
      // indication and costs us nothing extra since we already inflated
      // this much of the stream.
      //
      bool x64 (blank (l + 4, 4)  && stream (count (l), l + 8) &&
                blank (l + 20, 4) && stream (count (l + 16), l + 24));

      // In the x86 layout the two lists take 16 bytes, and what follows them
      // (if there are no script strings) is the type and pointer of each
      // asset and then the assets themselves. So for a fastfile with nothing
      // but the zone builder's rawfile we have the type at 16 and the
      // rawfile's name, compressed length, and length at 24.
      //
      if (empty != nullptr && !x64 && p->size () >= empty_size)
        *empty = count (l) == 0                              &&
                 count (l + 8) == 1                          &&
                 count (l + 16) == Game::ASSET_TYPE_RAWFILE &&
                 count (l + 32) == 0;

      return x64 ? arch::x64 : arch::x86;
    }

    // Determine whether a fastfile is one of ours in a format the game no
    // longer loads.
    //
    // Older IW4x versions wrote their fastfiles with their own magic and
    // format version and installations can still have these lying around.
    // The game refuses to load anything older than the current version, so
    // such a file is of no use to anyone.
    //
    bool
    outdated (const fs::path& f)
    {
      ifstream is (f, ios::binary);

      uint32_t h[2] {};
      is.read (reinterpret_cast<char*> (h), sizeof (h));

      return is.gcount () == static_cast<streamsize> (sizeof (h)) &&
             h[0] == XFILE_HEADER_IW4X                            &&
             h[1] < XFILE_VERSION_IW4X;
    }

    // Return true if f has the fastfile extension.
    //
    // We have to check this before looking at the contents. A backup that the
    // user made next to the original (mp_crash.ff.bak, say) has a valid
    // fastfile header, but IW4 never loads it and Unlinker cannot convert it.
    //
    // Note that Windows filenames are case-insensitive, so IW4 loads
    // mp_crash.FF as well.
    //
    bool
    fastfile (const fs::path& f)
    {
      return _wcsicmp (f.extension ().c_str (), L".ff") == 0;
    }
  }

  // The groups.
  //
  namespace
  {
    // There is one slightly awkward case in the zone layout. Steam puts
    // the Stimulus and Resurgence maps in zone/dlc, which is otherwise
    // one of the directories we use ourselves.
    //
    // We cannot simply move everything out of dlc, then. These files
    // belong to the game and, perhaps more importantly, Steam will put
    // them back whenever the user runs an integrity check. Keep the map
    // names here so the code that deals with our groups can leave these
    // particular files where they are.
    //
    const char* const official_dlc_maps[] = {
      "mp_complex", "mp_compact", "mp_storm",       "mp_overgrown", "mp_crash",
      "mp_abandon", "mp_vacant",  "mp_trailerpark", "mp_strike",    "mp_fuel2"
    };

    // Now a map is not represented by just one fastfile. Besides the
    // main zone there can be a loadscreen and localized variants, with
    // names such as localized_mp_crash or mp_crash_load. Comparing the
    // filenames directly would consequently make the list above rather
    // unpleasant.
    //
    // So reduce the filename back to the map name first. Strip the
    // extension, then the two decorations that the game adds around
    // that name. What remains is the name we can compare with
    // official_dlc_maps.
    //
    bool
    official_dlc (const string& f)
    {
      string m (fs::path (f).stem ().generic_string ());

      if (m.starts_with ("localized_"))
        m.erase (0, strlen ("localized_"));

      if (m.ends_with ("_load"))
        m.erase (m.size () - strlen ("_load"));

      return ranges::find (official_dlc_maps, m) !=
             ranges::end  (official_dlc_maps);
    }

    // With that special case out of the way we can describe the
    // directories that belong to us. Most are entirely ours. dlc is the
    // exception above: the directory is ours for the purpose of
    // arranging IW4x files, though some of the fastfiles in it are
    // Steam's.
    //
    // Note also that Steam's files are not necessarily in the x64 layout.
    // An installation of the older, x86 game has the same map packs in the
    // same place, only in the x86 layout, and these the x64 game cannot
    // load (it reads their asset lists with the x64 stride and crashes on
    // the first header). So for these we go by the layout rather than by
    // the name (see plan_conversion()).
    //
    // Perhaps the easiest way to represent this is to give each group
    // an optional test for such shared files. A null test means there
    // are none.
    //
    // What about the language directories? These hold the stock
    // fastfiles, but IW4x has localized fastfiles as well
    // (iw4x_localized_ui_mp, say), which the launcher installs under
    // source_root next to the other groups. So we list the languages too,
    // the same ones that IW4 has in its language table, and let the layout
    // decide what needs converting. A current Steam installation has the
    // stock files in the x64 layout, which plan_conversion() leaves alone.
    // An older installation has them in the x86 layout, which x64 IW4
    // cannot load (it crashes on the first header), so these are converted
    // along with ours, like Steam's map packs in dlc. Note that this means
    // probing every stock localized fastfile on every start, but that is
    // only a few bytes each.
    //
    // There is also the order in which the game looks for a fastfile: first
    // in patch, then in dlc, and only then in the directory of its language
    // (see FastFiles). So a fastfile in patch hides one by the same name in
    // dlc, and so on, which is why we keep these two in that order here and
    // mark them (see plan_conversion()).
    //
    struct group_type
    {
      const char* name;
      bool (*shared) (const string&); // NULL if none of it is shared.
      bool hides = false;             // Looked in before the groups below.
    };

    // Note that we keep the zonebuilder directory until the rawfiles and the
    // launcher stop installing it.
    //
    const group_type own_groups[] = {
      {"zonebuilder", nullptr},
      {"patch",       nullptr,       true},
      {"dlc",         &official_dlc, true},
      {"english",     nullptr},
      {"french",      nullptr},
      {"german",      nullptr},
      {"italian",     nullptr},
      {"spanish",     nullptr},
      {"british",     nullptr},
      {"russian",     nullptr},
      {"polish",      nullptr},
      {"korean",      nullptr},
      {"taiwanese",   nullptr},
      {"japanese",    nullptr},
      {"chinese",     nullptr},
      {"thai",        nullptr},
      {"leet",        nullptr},
      {"czech",       nullptr}
    };

  }

  // The plan.
  //
  namespace
  {
    // We may discover halfway through figuring out what needs doing
    // that the installation is not one we are prepared to change. By
    // then we don't want to have already moved some files around and,
    // perhaps, removed others.
    //
    // So first work out everything that would have to happen and record
    // it here. Only once we have the complete plan do we start carrying
    // it out. A refusal before that point then leaves the installation
    // exactly as we found it.
    //
    // Note that on x86 we also rearrange files (moving some and dropping
    // others) to bring older layouts into shape. The x64 game has no older
    // layout to speak of, and since the x86 game keeps reading the
    // originals, we only ever copy or convert them here. Which is a relief,
    // really, since a copy we get wrong can always be made again.
    //
    enum class action
    {
      copy,    // Copy the file, leaving the original where it is.
      convert, // Convert the file and write the result to `to`.
      remove   // Remove the file (`to` is empty).
    };

    // A step is one such operation, from one file to another.
    //
    struct step
    {
      zone::action act;
      fs::path from;
      fs::path to;
    };

    // And the plan is just these steps in the order in which we will
    // eventually perform them.
    //
    using plan = vector<step>;

    fs::path
    output_file (const step& s)
    {
      return fs::path (s.to) += ".out";
    }
  }

  // Planning.
  //
  namespace
  {
    // Whether t has to be brought up to date with f. That's the case if
    // there is nothing at t yet or if f has changed since we produced t.
    //
    // The latter matters since, unlike the stock fastfiles, IW4x's own files
    // change with every release. Note that we give t the modification time
    // of f once we produce it (see stamp()), so f has changed once the two
    // differ. Checking whether f is newer doesn't work: the launcher can
    // install files with times in the future (the release archive stores
    // them in UTC and the launcher extracts them in local time), and those
    // would then be converted again on every start. Could we compare
    // contents instead? We could, but reading every fastfile on every start
    // seems a steep price for that.
    //
    bool
    stale (const fs::path& f, const fs::path& t)
    {
      error_code ec;
      fs::file_time_type tt (fs::last_write_time (t, ec));

      if (ec)
        return true;

      fs::file_time_type ft (fs::last_write_time (f, ec));
      return !ec && ft != tt;
    }

    // Return the revision of the conversion that made the copies under
    // converted_root (see conversion_revision). Return 0 if we can't tell,
    // which means converting everything again.
    //
    unsigned int
    converted_revision ()
    {
      ifstream is (revision_file);

      unsigned int r (0);
      return is >> r ? r : 0;
    }

    // Record that the copies under converted_root come from the current
    // conversion. If this fails, then the next start converts everything
    // again, which costs time but is otherwise harmless.
    //
    // Note that we don't create converted_root just for this: with nothing
    // converted there is nothing for the revision to describe, and the
    // assets no longer need the directory at all.
    //
    void
    record_revision ()
    {
      if (error_code ec; !fs::is_directory (converted_root, ec))
        return;

      ofstream os (revision_file, ios::trunc);
      os << conversion_revision << '\n';
    }

    // Give t the modification time of f, which is how stale() tells that t
    // is up to date. If this fails, then the next start brings t up to date
    // again, which costs time but is otherwise harmless.
    //
    void
    stamp (const fs::path& f, const fs::path& t)
    {
      error_code ec;
      fs::file_time_type ft (fs::last_write_time (f, ec));

      if (!ec)
        fs::last_write_time (t, ft, ec);
    }

    // There are first the loose IW4x files. The launcher installs them into
    // source_basegame_root, and installations that go back far enough still
    // have them in legacy_basegame_root, which the x86 game folds into the
    // former. We leave both alone, since the x86 game keeps reading them,
    // and copy them into basegame_root.
    //
    // What if a file is in both places? That happens if the x86 game hasn't
    // got round to folding it yet. The copy in source_basegame_root is then
    // the one the launcher installed later, so that's the one we keep.
    //
    void
    plan_basegame (plan& p)
    {
      set<fs::path> seen;

      for (const fs::path& b: {source_basegame_root, legacy_basegame_root})
      {
        if (!fs::is_directory (b))
          continue;

        for (const fs::directory_entry& e: fs::recursive_directory_iterator (b))
        {
          if (!e.is_regular_file ())
            continue;

          fs::path r (e.path ().lexically_relative (b));

          if (!seen.insert (r).second)
            continue;

          fs::path t (basegame_root / r);

          if (stale (e.path (), t))
            p.push_back ({action::copy, e.path (), move (t)});
        }
      }

      // Drop the copies whose original is gone. The game reads whatever is
      // in basegame_root, so a copy we keep after a release (or the switch
      // from the rawfiles to the assets) drops its original would carry on
      // being loaded as if it were still installed. Nothing removes these
      // for us: the launcher and Xi only ever touch the originals.
      //
      // Note that we only put copies here, so anything we haven't seen in
      // either location above is one of ours that has outlived its original.
      //
      error_code ec;
      for (fs::recursive_directory_iterator i (basegame_root, ec), e;
           !ec && i != e;
           i.increment (ec))
      {
        if (!i->is_regular_file (ec))
          continue;

        if (!seen.contains (i->path ().lexically_relative (basegame_root)))
          p.push_back ({action::remove, i->path (), {}});
      }
    }

    // Whether f, a fastfile in one of the groups, is a leftover that its copy
    // under source_root (s) has replaced.
    //
    // The launcher installs IW4x's fastfiles under source_root and keeps only
    // those current, so a copy that an earlier install left in the group is
    // the older one.
    //
    // Steam's fastfiles are not leftovers. Its map packs in dlc we know by
    // name, the stock fastfiles in the language directories by their x64
    // layout (the copy under source_root is then the x86 game's).
    //
    bool
    leftover (const group_type& g, const fs::path& f, const fs::path& s)
    {
      if (g.shared != nullptr && g.shared (f.filename ().generic_string ()))
        return false;

      error_code ec;
      if (!fs::is_regular_file (s, ec))
        return false;

      return probe (f) != arch::x64;
    }

    // Then IW4x's own fastfiles. These can be under source_root and in the
    // groups (see leftover()), so we look in both places and convert each
    // into the same group under converted_root. If a fastfile is in both,
    // then the one in the group is a leftover and we convert the other.
    //
    // Steam's map packs in dlc are a little different. With the current game
    // they are in the x64 layout and the game reads them where Steam put
    // them. With an older installation, however, they are in the x86 layout
    // and need converting like the rest. So we look at the layout of these
    // as well. Note that since we walk the group before source_root, it is
    // the file in the group that decides, which is the one the game would
    // otherwise read. The x86 game writes x86 copies of the x64 map packs
    // under source_root, and converting those back would be rather
    // pointless.
    //
    void
    plan_conversion (plan& p)
    {
      // If the copies come from an earlier conversion, then convert them all
      // again, whatever stale() thinks of them.
      //
      const unsigned int r (converted_revision ());
      const bool redo (r < conversion_revision);

      if (redo)
        log ("converting all fastfiles again since they are from revision {} "
             "of the conversion instead of {}",
             r, conversion_revision);

      // The fastfiles that the groups so far hide from the ones that follow
      // (see group_type).
      //
      set<string> hidden;

      for (const group_type& g: own_groups)
      {
        set<string> seen;

        const fs::path gd (zone_root / g.name);
        const fs::path sd (source_root / g.name);

        for (const fs::path& d: {gd, sd})
        {
          if (!fs::is_directory (d))
            continue;

          for (const fs::directory_entry& e: fs::directory_iterator (d))
          {
            if (!fastfile (e.path ()) || !e.is_regular_file ())
              continue;

            string n (e.path ().filename ().generic_string ());

            // Skip a leftover. We get to its copy under source_root once we
            // are done with the group.
            //
            if (d == gd && leftover (g, e.path (), sd / n))
              continue;

            if (!seen.insert (n).second)
              continue;

            // The game never reads a fastfile that an earlier group hides, so
            // we don't convert it. Note that this is not just to save time.
            // An installation can have a fastfile here that the x86 game
            // loads but the converter rejects (one that was edited after it
            // was signed, say, so its hashes no longer match), and a fastfile
            // that fails to convert keeps the game from starting. An example
            // is an oilrig_load left in dlc, which the launcher installs into
            // patch.
            //
            if (hidden.contains (n))
              continue;

            // An old IW4x fastfile is something the game would refuse to load
            // whatever its layout. Better to leave it alone than to guess.
            //
            if (outdated (e.path ()))
              continue;

            bool empty;
            optional<arch> a (probe (e.path (), &empty));
            fs::path t (converted_root / g.name / n);

            // A fastfile with nothing in it gives the game nothing, but its
            // converted copy would still hide the fastfile by its name in a
            // later group. IW4x once installed an empty mp_shipment into
            // patch, for one, no launcher removed it when the release dropped
            // it, and it now hides the map in dlc. So we don't convert an
            // empty fastfile and drop its copy if we made one earlier.
            //
            if (empty)
            {
              error_code ec;

              if (fs::exists (t, ec))
                p.push_back ({action::remove, move (t), {}});

              continue;
            }

            // If one of Steam's files is in the x64 layout, then the game
            // reads it in place. That is, unless we converted an x86 version
            // of it earlier, since converted_root comes first in the search
            // path. This happens when Steam brings the x64 map packs into an
            // older installation (with an update, say), and we don't want the
            // old copy to shadow them, so we drop it.
            //
            if (a == arch::x64 && g.shared != nullptr && g.shared (n))
            {
              error_code ec;

              if (fs::exists (t, ec))
                p.push_back ({action::remove, move (t), {}});

              continue;
            }

            // Anything that isn't in the x86 layout is not something this
            // conversion knows what to do with.
            //
            if (a != arch::x86)
              continue;

            // The game finds the converted copy of this one, then.
            //
            if (g.hides)
              hidden.insert (n);

            if (redo || stale (e.path (), t))
              p.push_back ({action::convert, e.path (), move (t)});
          }
        }

        // Drop the copies whose original is gone from both the group and
        // source_root, for the same reason as in plan_basegame(): since
        // converted_root comes first in the search path, the game would keep
        // loading such a copy (say, a team fastfile that the assets no longer
        // ship) as if it were still installed.
        //
        error_code ec;
        for (fs::directory_iterator i (converted_root / g.name, ec), e;
             !ec && i != e;
             i.increment (ec))
        {
          if (!fastfile (i->path ()) || !i->is_regular_file (ec))
            continue;

          if (!seen.contains (i->path ().filename ().generic_string ()))
            p.push_back ({action::remove, i->path (), {}});
        }
      }
    }

    // Each phase is planned once the one before it has been carried out, so
    // that it sees the layout left behind. Note that on x86 we also recover
    // the stock layout from an older converter and take over IW4x's
    // fastfiles before converting, which the x64 game has no use for.
    //
    struct phase_type
    {
      const char* name;
      void (*make) (plan&);
    };

    const phase_type phases[] = {
      {"copying IW4x's own files into \"" BASEGAME "\"", &plan_basegame},
      {"converting IW4x's fastfiles",                     &plan_conversion}
    };
  }

  // Progress.
  //
  namespace
  {
    // We don't really want the conversion machinery to know whether
    // there is a window watching it. In fact, for some of the work
    // below there cannot be one yet. So keep the reporting interface
    // small enough that we can use the same conversion path in either
    // case.
    //
    // There is one slightly awkward case here. A converter can sit on
    // the same fastfile for a few minutes, during which neither the
    // running set nor the completed count changes. We still need to
    // give the presentation side a chance to move. And this is what
    // tick() is for.
    //
    class progress
    {
    public:
      virtual
      ~progress () = default;

      // Keep the names in start order. The first one will normally be
      // the one we show if there is not enough room to show them all.
      //
      virtual void
      running (const vector<string>&) = 0;

      // Pass the completed count rather than "one more". This way whoever
      // is watching does not have to keep another copy of the conversion
      // accounting.
      //
      virtual void
      finished (size_t) = 0;

      // A conversion may sit on the same fastfile for minutes. In that
      // case neither running() nor finished() gives the presentation
      // side anything to do. tick() is the way through which animation
      // and window messages continue to make progress in the meantime.
      //
      virtual void
      tick () = 0;
    };

    // Before the window appears there is nowhere for progress to go.
    // Perhaps the obvious alternative would be to sprinkle tests around
    // the conversion calls. A sink is simpler and, more importantly,
    // keeps this distinction out of the conversion code.
    //
    class silent_progress: public progress
    {
    public:
      void
      running (const vector<string>&) override {}

      void
      finished (size_t) override {}

      void
      tick () override {}
    };

    const char* const window_class ("IW4xZoneConvert");

    const int window_width  (480);
    const int window_height (170);
    const int margin        (20);
    const int bar_height    (16);

    const float sweep_period   (1.9f);
    const float sweep_extent   (0.32f);
    const float sweep_strength (0.5f);

    const float fill_speed (6.0f);

    // COLORREF has the channels packed in the somewhat unfortunate BGR
    // order. Perhaps the easiest way to avoid thinking about that
    // throughout paint() is to interpolate one byte at a time here and
    // put the result back together.
    //
    COLORREF
    blend (COLORREF f, COLORREF t, float a)
    {
      auto c = [f, t, a] (int s)
      {
        float x (static_cast<float> ((f >> s) & 0xFF));
        float y (static_cast<float> ((t >> s) & 0xFF));

        return static_cast<COLORREF> (lround (x + (y - x) * a)) & 0xFF;
      };

      return c (0) | (c (8) << 8) | (c (16) << 16);
    }

    // Now, with several converters there isn't really a single useful
    // name for what is happening. Showing every name would presumably
    // be worse since the line would constantly change width. So use the
    // first one and mention how many are behind it.
    //
    // The empty case is the little gap after the converters have gone
    // away but before the surrounding work is done.
    //
    string
    describe (const vector<string>& ns)
    {
      if (ns.empty ())
        return "Finishing up";

      if (ns.size () == 1)
        return format ("Converting {}", ns.front ());

      return format ("Converting {} (+{} more)", ns.front (), ns.size () - 1);
    }

    // It is tempting to use the system progress control here. The
    // problem is that we need two different pieces of information
    // from the same bar. Its filled part tells us how much work is
    // complete. At the same time we need some motion when one
    // fastfile leaves that fill unchanged for a long time.
    //
    // The system control can give us a determinate bar or a marquee,
    // but not quite this combination. So draw the small thing
    // ourselves and run a shimmer through the part that is already
    // filled.
    //
    // If creating the window fails, carry on without it. There is
    // nothing in this UI that controls the conversion, so losing the
    // UI should not change what the conversion does.
    //
    // @@: But maybe we should error out?
    //
    class window_progress: public progress
    {
    public:
      window_progress (const string& title, size_t total);

      ~window_progress () override;

      window_progress (const window_progress&) = delete;
      window_progress& operator= (const window_progress&) = delete;

      void
      running (const vector<string>&) override;

      void
      finished (size_t) override;

      void
      tick () override;

    private:
      static LRESULT CALLBACK
      proc (HWND, UINT, WPARAM, LPARAM);

      void
      paint (HDC);

      void
      pump () const;

      HWND w_ = nullptr;
      HFONT font_ = nullptr;

      vector<string> running_;
      size_t done_ = 0;
      size_t total_ = 0;

      // Do not advance either animation by "one frame". There isn't
      // really such a thing here since tick() is called by the
      // conversion and may arrive quite irregularly. Instead remember
      // when the last one happened and advance from elapsed time.
      //
      uint64_t frame_ = 0;
      float sweep_ = 0.0f;
      float fill_ = 0.0f;
    };

    window_progress::
    window_progress (const string& t, size_t n)
        : total_ (n)
    {
      static const bool registered = []
      {
        WNDCLASSEXA c {};
        c.cbSize = sizeof (c);
        c.lpfnWndProc = &window_progress::proc;
        c.hInstance = GetModuleHandleA (nullptr);
        c.hCursor = LoadCursorA (nullptr, IDC_ARROW);
        c.lpszClassName = window_class;

        return RegisterClassExA (&c) != 0;
      } ();

      if (!registered)
        return;

      int x ((GetSystemMetrics (SM_CXSCREEN) - window_width) / 2);
      int y ((GetSystemMetrics (SM_CYSCREEN) - window_height) / 2);

      w_ = CreateWindowExA (WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
                            window_class,
                            t.c_str (),
                            WS_POPUP | WS_CAPTION | WS_VISIBLE,
                            x, y, window_width, window_height,
                            nullptr, nullptr, GetModuleHandleA (nullptr), this);

      if (w_ == nullptr)
        return;

      NONCLIENTMETRICSA m {};
      m.cbSize = sizeof (m);

      if (SystemParametersInfoA (SPI_GETNONCLIENTMETRICS, sizeof (m), &m, 0))
        font_ = CreateFontIndirectA (&m.lfMessageFont);

      frame_ = GetTickCount64 ();

      SetForegroundWindow (w_);
      tick ();
    }

    window_progress::
    ~window_progress ()
    {
      if (w_ != nullptr)
      {
        DestroyWindow (w_);
        w_ = nullptr;

        // DestroyWindow() is synchronous as far as destruction itself
        // is concerned, though it may leave ordinary messages queued
        // for this thread. Give them the same treatment as during
        // conversion.
        //
        pump ();
      }

      if (font_ != nullptr)
      {
        DeleteObject (font_);
        font_ = nullptr;
      }
    }

    void window_progress::
    running (const vector<string>& ns)
    {
      running_ = ns;
      tick ();
    }

    void window_progress::
    finished (size_t n)
    {
      done_ = n;
      tick ();
    }

    void window_progress::
    tick ()
    {
      if (w_ == nullptr)
        return;

      uint64_t now (GetTickCount64 ());
      float d (static_cast<float> (now - frame_) / 1000.0f);

      frame_ = now;
      sweep_ = fmod (sweep_ + d / sweep_period, 1.0f);

      float t (total_ != 0
               ? static_cast<float> (done_) / static_cast<float> (total_)
               : 0.0f);

      fill_ += (t - fill_) * std::min (1.0f, d * fill_speed);

      InvalidateRect (w_, nullptr, FALSE);
      UpdateWindow (w_);

      pump ();
    }

    LRESULT CALLBACK window_progress::
    proc (HWND w, UINT m, WPARAM wp, LPARAM lp)
    {
      if (m == WM_NCCREATE)
      {
        auto* c (reinterpret_cast<CREATESTRUCTA*> (lp));
        SetWindowLongPtrA (w, GWLP_USERDATA,
                           reinterpret_cast<LONG_PTR> (c->lpCreateParams));
      }

      auto* p (reinterpret_cast<window_progress*> (
                 GetWindowLongPtrA (w, GWLP_USERDATA)));

      switch (m)
      {
        case WM_PAINT:
        {
          if (p == nullptr)
            break;

          PAINTSTRUCT ps {};
          p->paint (BeginPaint (w, &ps));
          EndPaint (w, &ps);

          return 0;
        }

        case WM_ERASEBKGND: return 1;
        case WM_CLOSE:          return 0;
      }

      return DefWindowProcA (w, m, wp, lp);
    }

    void window_progress::
    paint (HDC dc)
    {
      RECT cl {};
      GetClientRect (w_, &cl);

      LONG w (cl.right - cl.left);
      LONG h (cl.bottom - cl.top);

      // Draw into a bitmap and blit it in one go. The bar is painted column by
      // column, which straight onto the window would show as tearing.
      //
      HDC       b  (CreateCompatibleDC (dc));
      HBITMAP bm (CreateCompatibleBitmap (dc, w, h));
      HGDIOBJ ob (SelectObject (b, bm));

      COLORREF back (GetSysColor (COLOR_BTNFACE));
      COLORREF accent (GetSysColor (COLOR_HIGHLIGHT));
      COLORREF track (blend (back, GetSysColor (COLOR_BTNSHADOW), 0.45f));

      auto fill = [b] (const RECT& r, COLORREF c)
      {
        HBRUSH br (CreateSolidBrush (c));
        FillRect (b, &r, br);
        DeleteObject (br);
      };

      fill (cl, back);

      SetBkMode (b, TRANSPARENT);
      SetTextColor (b, GetSysColor (COLOR_BTNTEXT));

      HGDIOBJ of (font_ != nullptr ? SelectObject (b, font_) : nullptr);

      auto write = [b, w] (const string& s, LONG top, UINT fm)
      {
        RECT r {margin, top, w - margin, top + 20};
        DrawTextA (b, s.c_str (), -1, &r, fm | DT_SINGLELINE | DT_NOPREFIX);
      };

      write (describe (running_), margin, DT_LEFT | DT_PATH_ELLIPSIS);

      RECT bar {margin, margin + 34, w - margin, margin + 34 + bar_height};

      write (format ("{} of {} fastfiles", done_, total_),
             bar.bottom + 14,
             DT_LEFT);

      fill (bar, track);

      float span (static_cast<float> (bar.right - bar.left));
      float filled (span * std::clamp (fill_, 0.0f, 1.0f));

      float sw (span * sweep_extent);
      float at (-sw + sweep_ * (span + 2.0f * sw));

      for (float c (0.0f); c < filled; ++c)
      {
        float d (std::abs (c - at) / sw);
        float s (d < 1.0f ? (1.0f - d) * (1.0f - d) * sweep_strength : 0.0f);

        LONG l (bar.left + static_cast<LONG> (c));
        RECT r {l, bar.top, l + 1, bar.bottom};

        fill (r, blend (accent, RGB (255, 255, 255), s));
      }

      if (of != nullptr)
        SelectObject (b, of);

      BitBlt (dc, 0, 0, w, h, b, 0, 0, SRCCOPY);

      SelectObject (b, ob);
      DeleteObject (bm);
      DeleteDC (b);
    }

    void window_progress::
    pump () const
    {
      MSG m;

      while (PeekMessageA (&m, nullptr, 0, 0, PM_REMOVE))
      {
        TranslateMessage (&m);
        DispatchMessageA (&m);
      }
    }
  }

  // Execution.
  //
  namespace
  {
    void
    mkdir_p (const fs::path& d)
    {
      // There isn't much to do here. Some prefix of d will presumably
      // already exist and create_directories() is happy with that. So
      // just ask for the whole thing and see what came of it.
      //
      error_code ec;
      fs::create_directories (d, ec);

      if (ec)
        fail ("\"{}\" could not be created: {}.\n\n"
              "The game has nowhere to put the files it reads, so it cannot start.",
              d.generic_string (), ec.message ());
    }

    void
    do_copy (const step& s)
    {
      // The plan doesn't contain mkdir steps. Maybe it could, but then every
      // copy would have to carry around the fact that its parent may or may
      // not exist. It's simpler to deal with that here where we actually need
      // it.
      //
      // Note that the original stays where it is, since the x86 game keeps
      // reading it.
      //
      mkdir_p (s.to.parent_path ());

      error_code ec;
      fs::copy_file (s.from, s.to, fs::copy_options::overwrite_existing, ec);

      if (ec)
        fail ("\"{}\" could not be copied to \"{}\": {}.\n\n"
              "This game reads that file from where it was being copied to, so it "
              "cannot start until the copy goes through.",
              s.from.generic_string (), s.to.generic_string (), ec.message ());

      stamp (s.from, s.to);
    }

    void
    do_remove (const step& s)
    {
      // Note that a file we cannot remove would keep shadowing the one the
      // game should read, so this is as fatal as a failed copy.
      //
      error_code ec;
      fs::remove (s.from, ec);

      if (ec)
        fail ("\"{}\" could not be removed: {}.\n\n"
              "The game would read this file instead of the one that replaces it, "
              "so it cannot start until the file is gone.",
              s.from.generic_string (), ec.message ());
    }

    // Most actions are things we can do here and now. Conversion is a
    // little different since doing it means starting Unlinker and
    // waiting for it later.
    //
    // We could represent that separately. But there is only one such
    // action, so perhaps the simplest representation is no apply
    // function. This gives execute() the distinction it needs without
    // teaching it about individual action values.
    //
    struct action_type
    {
      const char* doing;
      void (*apply) (const step&); // NULL for the actions that spawn.
    };

    // Note that this is indexed by action below, so its order is the
    // enum's order.
    //
    const action_type actions[] = {
      {"copying",    &do_copy},
      {"converting", nullptr},
      {"dropping",   &do_remove}
    };

    const action_type&
    info (action a)
    {
      return actions[static_cast<size_t> (a)];
    }

    // Unlinker sits next to the game, which makes starting it fairly
    // simple. The command line looks slightly odd with the executable
    // in it as {0} despite passing c separately to CreateProcessA().
    // That is argv[0] for the child. {1} is the output directory, {2}
    // is the fastfile, and {3} the search path options (see below).
    //
    const char* const converter_name ("Unlinker.exe");
    const char* const converter_args (
      R"("{0}" --game IW4 --convert-to IW4MS{3} -o "{1}" "{2}")");

    // The models of IW4x's map packs keep their surfaces outside the
    // fastfile, in models/<name> files inside the iwds. Unlinker embeds
    // them into the converted fastfile, provided it can find the iwds. So
    // point it at the directories the launcher installs them into. Note
    // that Unlinker fails on a search path that does not exist, so we only
    // pass the ones that do.
    //
    string
    converter_search_paths ()
    {
      string r;

      for (const fs::path& d: {source_basegame_root, legacy_basegame_root})
      {
        error_code ec;
        if (!fs::is_directory (d, ec))
          continue;

        r += r.empty () ? " --search-path \"" : ";";
        r += d.generic_string ();
      }

      if (!r.empty ())
        r += '"';

      return r;
    }

    // The converters take much longer than this, of course. This is
    // just how long we let WaitForMultipleObjects() keep us before
    // giving the progress window another chance to animate.
    //
    const DWORD frame_interval (16);

    // Return the converter's process handle. Return NULL if it could not be
    // started, with what went wrong in e. Whether IW4x can carry on is then
    // up to the caller (see spawn()).
    //
    HANDLE
    start (const step& s, string& e)
    {
      string c (converter_name);
      string o (s.to.parent_path ().generic_string ());
      string f (s.from.generic_string ());

      // We have Unlinker write its output to a separate log file which
      // we append to our own log once the process has exited (see
      // collect()).
      //
      // For this to work, the file handle must be inheritable by the
      // child process so we can specify it as the handle for both its
      // standard output and standard error streams at process creation.
      //
      SECURITY_ATTRIBUTES sa {};
      sa.nLength = sizeof (sa);
      sa.bInheritHandle = TRUE;

      // We use a separate log file for each fastfile since we may have
      // several instances of Unlinker running concurrently. This allows
      // us to collect the entire output of each invocation and retain
      // the context in which its diagnostics were issued when incorporating
      // them into our log.
      //
      HANDLE l (CreateFileA (output_file (s).string ().c_str (),
                             GENERIC_WRITE,
                             FILE_SHARE_READ,
                             &sa,
                             CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL,
                             nullptr));

      STARTUPINFOA si {};
      si.cb = sizeof (si);
      si.dwFlags = STARTF_USESHOWWINDOW;
      si.wShowWindow = SW_HIDE;

      // Failing to open the log should not turn into failing the
      // conversion. If that happened then maybe the log itself would be
      // the reason the game could no longer start. So redirect if we
      // have a handle and otherwise let Unlinker run without it.
      //
      if (l != INVALID_HANDLE_VALUE)
      {
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = l;
        si.hStdError = l;
      }

      const string p (converter_search_paths ());
      string cl (vformat (converter_args, make_format_args (c, o, f, p)));

      PROCESS_INFORMATION pi {};

      // CreateProcessA() may modify the command line, hence the mutable
      // data().
      //
      // Handle inheritance is interesting only when l exists. If it
      // doesn't, leave inheritance off instead of perhaps handing the
      // child some other inheritable handle that happens to exist in
      // the game.
      //
      bool r (CreateProcessA (c.c_str (),
                              cl.data (),
                              nullptr,
                              nullptr,
                              l != INVALID_HANDLE_VALUE,
                              CREATE_NO_WINDOW,
                              nullptr,
                              nullptr,
                              &si,
                              &pi) != FALSE);

      // Save this before doing any cleanup. GetLastError() is basically
      // a bit of ambient state and some innocent Win32 call below could
      // replace it.
      //
      e = r ? string () : Utils::GetLastWindowsError ();

      if (l != INVALID_HANDLE_VALUE)
        CloseHandle (l);

      if (!r)
        return nullptr;

      // We only keep the process around so we can wait for it. The
      // initial thread handle has no further use here.
      //
      CloseHandle (pi.hThread);

      return pi.hProcess;
    }

    string
    reject (const step& s, DWORD e)
    {
      // There are a few ways a conversion can look finished without
      // giving us a usable fastfile. Start with what Unlinker itself
      // reported.
      //
      if (e != 0)
        return format ("{} exited with code {}", converter_name, e);

      // Maybe it returned success but never produced the file. Strange,
      // but there is nothing for the game to load in that case.
      //
      if (!fs::exists (s.to))
        return format ("{} wrote nothing to \"{}\"", converter_name, s.to.generic_string ());

      // And maybe there is a file but it isn't actually the conversion
      // we asked for. Probe it rather than assuming a zero exit code
      // implies the right layout.
      //
      if (probe (s.to) != arch::x64)
        return format ("\"{}\" did not come out in the x64 layout", s.to.generic_string ());

      return {};
    }

    // What to do when a converter cannot run at all, as opposed to failing
    // to convert its fastfile.
    //
    // For IW4x's fastfiles this is the end, since IW4 cannot start without
    // them. It does start without the mods' and user maps' fastfiles, so for
    // these we log it and fail the ones concerned (see below).
    //
    enum class severity
    {
      fatal,
      recoverable
    };

    // A fastfile for which the conversion failed.
    //
    // We distinguish the case where Unlinker was unable to load the
    // original fastfile since this normally indicates a problem with
    // the user's installation. Knowing this allows us to issue a more
    // useful diagnostic once the conversion process has finished.
    //
    struct failure
    {
      fs::path from;
      bool     damaged = false;
    };

    // Collect the output of the Unlinker invocation for the specified
    // step and return true if it appears to have failed to load the
    // original fastfile.
    //
    bool
    collect (const step& s)
    {
      const fs::path f (output_file (s));
      string o;

      {
        ifstream is (f, ios::binary);
        o.assign (istreambuf_iterator<char> (is), istreambuf_iterator<char> ());
      }

      error_code ec;
      fs::remove (f, ec);

      if (ofstream os (log_file, ios::app | ios::binary); os.is_open ())
        os << o;

      // Unfortunately, the exit status alone does not tell us at what
      // point Unlinker failed. Of particular interest to us is whether
      // it managed to load the original fastfile, since a failure to do
      // so is something the user may be able to rectify by repairing
      // their installation.
      //
      // For now we infer this from the diagnostics issued by Unlinker.
      //
      // @@ It would be good to have Unlinker communicate this distinction
      //    via its exit status so that we don't have to rely on the
      //    wording of its diagnostics here.
      //
      return o.find ("Failed to load zone") != string::npos ||
             o.find ("Could not find file") != string::npos;
    }

    // Fail with the message m if s is fatal. Otherwise, log l, which says the
    // same as a log line.
    //
    void
    report (severity s, const string& m, const string& l)
    {
      if (s == severity::fatal)
        fail (m);

      log (l);
    }

    // Run the conversions and return the fastfiles that could not be
    // converted.
    //
    vector<failure>
    spawn (const vector<const step*>& ss, progress& pg, severity sv)
    {
      if (!fs::exists (converter_name))
      {
        report (sv,
                format ("IW4x's own fastfiles are in the x86 layout, which "
                        "have to be converted before the game can read them, "
                        "and {} was not found next to the game.\n\n"
                        "If you did install it, antivirus software such as "
                        "Windows Defender may have quarantined it. Add an "
                        "exclusion for the IW4x folder and start the game "
                        "again.",
                        converter_name),
                format ("{} was not found next to the game", converter_name));

        vector<failure> r;

        for (const step* s: ss)
          r.push_back ({s->from});

        return r;
      }

      // One converter per processor seems like a reasonable place to
      // start. There is one Win32 nuisance though.
      // WaitForMultipleObjects() can only watch MAXIMUM_WAIT_OBJECTS
      // handles in one call. Since the loop below waits on every
      // running converter together, that gives us a natural ceiling.
      //
      // And, of course, there is no point reserving more slots than
      // fastfiles.
      //
      SYSTEM_INFO si {};
      GetNativeSystemInfo (&si);

      size_t l (std::min<size_t> (
                  std::clamp<size_t> (si.dwNumberOfProcessors,
                                      1,
                                      MAXIMUM_WAIT_OBJECTS),
                  ss.size ()));

      log ("converting {} fastfiles, {} at a time", ss.size (), l);

      // The interesting thing about a running converter is its process
      // handle and which step produced it. We cannot use the vector
      // position for the latter since entries disappear from the middle
      // as processes finish.
      //
      struct running
      {
        HANDLE h;
        size_t s;
      };

      vector<running> rs;
      vector<failure> failed;

      // next walks the not-yet-started part of ss. done is for the
      // progress bar and counts finished attempts, successful or
      // otherwise.
      //
      size_t next (0);
      size_t done (0);

      // Keep going for as long as there is something waiting to start
      // or something we have started and still need to collect.
      //
      while (next < ss.size () || !rs.empty ())
      {
        // Remember the size before filling the free slots. If it
        // changes then the set of names shown by the progress window
        // changes too.
        //
        size_t n (rs.size ());

        // Fill all available slots before waiting. Then whenever one
        // converter finishes, the next trip around the loop starts its
        // replacement.
        //
        while (rs.size () < l && next < ss.size ())
        {
          const step& s (*ss[next]);
          string e;

          if (HANDLE h = start (s, e); h != nullptr)
            rs.push_back ({h, next});
          else
          {
            // If one Unlinker cannot even start, trying another fastfile is
            // unlikely to teach us anything new. This is presumably an
            // installation problem, or perhaps antivirus got involved, so
            // stop here. If we may carry on, then we fail this fastfile
            // instead, and the others presumably follow.
            //
            // @@ Maybe we should disambiguate the cause?
            //
            report (sv,
                    format ("\"{}\" could not be started: {}\n\n"
                            "Antivirus software such as Windows Defender "
                            "often blocks or quarantines it. Add an "
                            "exclusion for the IW4x folder and start the "
                            "game again.",
                            converter_name, e),
                    format ("could not convert \"{}\": {} could not be "
                            "started: {}",
                            s.from.generic_string (), converter_name, e));

            collect (s);
            failed.push_back ({s.from});
            pg.finished (++done);
          }

          ++next;
        }

        if (rs.size () != n)
        {
          // Perhaps pg could take the steps directly, but then the
          // progress code would have to know what a step is. All it
          // really wants here are the names currently being worked on.
          //
          vector<string> ns;

          for (const running& r: rs)
            ns.push_back (ss[r.s]->from.filename ().generic_string ());

          pg.running (ns);
        }

        // Nothing to wait for if no converter could start.
        //
        if (rs.empty ())
          continue;

        // WaitForMultipleObjects() wants just handles, so make that
        // view of the running set. It is small and only lives for this
        // wait.
        //
        vector<HANDLE> hs;

        for (const running& r: rs)
          hs.push_back (r.h);

        DWORD w (WaitForMultipleObjects (static_cast<DWORD> (hs.size ()),
                                         hs.data (),
                                         FALSE,
                                         frame_interval));

        // This is by far the normal result. Sixteen milliseconds is
        // nothing compared to converting a fastfile, so usually all we
        // have learned is that the progress window gets another frame.
        //
        if (w == WAIT_TIMEOUT)
        {
          pg.tick ();
          continue;
        }

        // If the wait itself fails then we have lost the useful way of
        // telling which converter is done. Maybe we could start polling
        // every process individually at this point, but there isn't
        // much value in inventing a second scheduler for what is
        // already a fairly exceptional failure.
        //
        // If we may carry on, then stop the converters that are still running
        // and fail their fastfiles along with those that are yet to start.
        //
        if (w == WAIT_FAILED)
        {
          const string e (Utils::GetLastWindowsError ());

          report (sv,
                  format ("Waiting for {} failed: {}\n\n"
                          "The game cannot tell whether the fastfiles were "
                          "converted. Start it again.",
                          converter_name, e),
                  format ("waiting for {} failed: {}", converter_name, e));

          for (const running& r: rs)
          {
            TerminateProcess (r.h, 1);
            WaitForSingleObject (r.h, 5000);
            CloseHandle (r.h);

            error_code ec;
            fs::remove (ss[r.s]->to, ec);

            collect (*ss[r.s]);
            failed.push_back ({ss[r.s]->from});
          }

          for (; next < ss.size (); ++next)
            failed.push_back ({ss[next]->from});

          break;
        }

        // We asked for any one process, so Windows gives us its index
        // relative to WAIT_OBJECT_0. hs mirrors rs, which makes the
        // same index useful in both.
        //
        size_t i (w - WAIT_OBJECT_0);
        const step& s (*ss[rs[i].s]);

        // A signalled process handle should have an exit code waiting
        // for us. Still, start with failure. If GetExitCodeProcess()
        // somehow fails, then guessing success would be the unfortunate
        // direction to guess in.
        //
        DWORD e (1);
        GetExitCodeProcess (rs[i].h, &e);
        CloseHandle (rs[i].h);
        rs.erase (rs.begin () + static_cast<ptrdiff_t> (i));

        const bool d (collect (s));

        if (string r (reject (s, e)); !r.empty ())
        {
          // There may be a partial output from a failed conversion. Leaving it
          // there is particularly awkward since the next run may see a file in
          // the converted tree and conclude this step has already
          // happened.
          //
          // So remove whatever Unlinker left behind. If that removal
          // itself fails, the original conversion failure is still the
          // useful thing to report here.
          //
          error_code ec;
          fs::remove (s.to, ec);

          log ("could not convert \"{}\": {}", s.from.generic_string (), r);
          failed.push_back ({s.from, d});
        }
        else
          stamp (s.from, s.to);

        // "Finished" here means this converter is no longer running. A
        // rejected result still counts, otherwise the bar would stop
        // short with no work left in rs.
        //
        pg.finished (++done);
      }

      return failed;
    }

    vector<failure>
    execute (const plan& p, progress& pg)
    {
      // Most of the plan can simply be executed as we walk it.
      // Conversion is the odd bit since doing one at a time would spend
      // minutes serializing work that has no reason to wait for its
      // neighbour.
      //
      // So keep those steps aside and let spawn() deal with them
      // together once all the cheap work is done.
      //
      vector<const step*> ss;

      for (const step& s: p)
      {
        const action_type& a (info (s.act));

        if (a.apply == nullptr)
        {
          ss.push_back (&s);
          continue;
        }

        if (s.to.empty ())
          log ("{} \"{}\"", a.doing, s.from.generic_string ());
        else
          log ("{} \"{}\" to \"{}\"",
               a.doing,
               s.from.generic_string (),
               s.to.generic_string ());

        a.apply (s);
      }

      // If there were no conversions then we are done already. This
      // lets spawn() assume it has some actual work, which makes its
      // concurrency calculation pleasantly straightforward.
      //
      return ss.empty ()
        ? vector<failure> ()
        : spawn (ss, pg, severity::fatal);
    }
  }

  // The mods and user maps.
  //
  namespace
  {
    // Mods (mods/<name>/mod.ff) and user maps (usermaps/<name>/<name>.ff and
    // <name>_load.ff) come with fastfiles, and almost all of them were built
    // for x86. x64 cannot load these (it reads their pointers as eight bytes
    // and crashes), so we convert them like IW4x's fastfiles.
    //
    // The difference is that these files come from servers. The client checks
    // the files that it has against the server's list (see Download) and the
    // user map hash (see Maps), and a server serves the files that it has, so
    // all of these have to see the original. So we leave the original where
    // it is and put the copy under converted_root at the original's path. IW4
    // then reads the copy as long as it is current (see FastFiles).
    //
    const fs::path mods_root ("mods");
    const fs::path usermaps_root ("usermaps");

    // Return where f's copy goes. Return nullopt if f is not a relative path
    // inside the installation. The names come from fs_game and the servers,
    // so we check them and don't trust them.
    //
    optional<fs::path>
    user_copy (const fs::path& f)
    {
      const fs::path n (f.lexically_normal ());

      if (n.empty () || n.has_root_path ())
        return nullopt;

      if (ranges::find (n, fs::path ("..")) != n.end ())
        return nullopt;

      return converted_root / n;
    }

    // The converter is run by the download thread as well as the main
    // thread, and two conversions that write one fastfile would write over
    // each other.
    //
    mutex user_mutex;

    // See ZoneConvert::UpdateUserZone() for details.
    //
    optional<string>
    update_user_zone (const fs::path& f)
    {
      lock_guard<mutex> l (user_mutex);

      const optional<fs::path> t (user_copy (f));

      if (!t)
        return format ("\"{}\" is not inside the game's directory",
                       f.generic_string ());

      // A fastfile that is not in the x86 layout IW4 reads as it is. If it
      // can't, then it refuses the fastfile the same as it would without us.
      // A copy that an earlier x86 version left behind is no longer read
      // (stale() says so), and we drop it while at it.
      //
      if (probe (f) != arch::x86)
      {
        error_code ec;
        fs::remove (*t, ec);

        return nullopt;
      }

      if (!stale (f, *t))
        return nullopt;

      // This is a single fastfile and there is no window to show for it.
      // Whoever asked (a download, say) shows that something is happening
      // in some other way.
      //
      const step s {action::convert, f, *t};
      silent_progress pg;

      if (!spawn ({&s}, pg, severity::recoverable).empty ())
        return format ("\"{}\" could not be converted (see \"{}\")",
                       f.generic_string (), log_file);

      return nullopt;
    }

    // See ZoneConvert::UserZoneSearchPath() for details.
    //
    optional<string>
    user_search_path (const fs::path& f)
    {
      const optional<fs::path> t (user_copy (f));

      // Note that stale() is also true if there is no copy.
      //
      if (error_code ec; !t || !fs::exists (f, ec) || stale (f, *t))
        return nullopt;

      string r (t->parent_path ().generic_string () + '/');
      ranges::replace (r, '/', '\\');

      return r;
    }

    // Return what the directory d has in it, if it exists. We stop at the
    // first error, since what we do with these at startup is only tidying up
    // and converting ahead of time. The user maps get converted on demand
    // anyway (see update_user_zone()).
    //
    vector<fs::directory_entry>
    entries (const fs::path& d)
    {
      vector<fs::directory_entry> r;

      error_code ec;
      for (fs::directory_iterator i (d, ec), e; !ec && i != e; i.increment (ec))
        r.push_back (*i);

      return r;
    }

    // As above but return the regular files under d, at any depth.
    //
    vector<fs::path>
    files (const fs::path& d)
    {
      vector<fs::path> r;

      error_code ec;
      for (fs::recursive_directory_iterator i (d, ec), e;
           !ec && i != e;
           i.increment (ec))
      {
        if (i->is_regular_file (ec))
          r.push_back (i->path ());
      }

      return r;
    }

    // At startup we drop the copies that are of no further use. A copy whose
    // original is gone is never read again. And if the conversion's revision
    // has changed, then we drop the mods' copies as well, which are made
    // again as each mod loads. As for the user maps' copies, plan_user_maps()
    // makes them again right away.
    //
    void
    plan_user_drops (plan& p)
    {
      const bool redo (converted_revision () < conversion_revision);

      for (const fs::path& r: {mods_root, usermaps_root})
      {
        for (fs::path& c: files (converted_root / r))
        {
          error_code ec;
          const bool orphan (
            !fs::exists (c.lexically_relative (converted_root), ec));

          if (orphan || (redo && r == mods_root))
            p.push_back ({action::remove, move (c), {}});
        }
      }
    }

    // We also convert the user maps that are already installed, the same as
    // IW4x's fastfiles. A mod waits until it loads, since there is usually
    // only one in use.
    //
    void
    plan_user_maps (plan& p)
    {
      const bool redo (converted_revision () < conversion_revision);

      for (const fs::directory_entry& m: entries (usermaps_root))
      {
        if (error_code ec; !m.is_directory (ec))
          continue;

        for (const fs::directory_entry& e: entries (m.path ()))
        {
          const fs::path& f (e.path ());

          if (error_code ec; !fastfile (f) || !e.is_regular_file (ec))
            continue;

          fs::path t (converted_root / f);

          // As in update_user_zone(), anything not in the x86 layout needs no
          // copy.
          //
          if (probe (f) != arch::x86)
          {
            if (error_code ec; fs::exists (t, ec))
              p.push_back ({action::remove, move (t), {}});

            continue;
          }

          if (redo || stale (f, t))
            p.push_back ({action::convert, f, move (t)});
        }
      }
    }

    // Unlike IW4x's fastfiles, IW4 starts fine without these, so here we
    // only log what goes wrong. A user map that couldn't be converted is
    // then converted again once it loads, and fails to load if that fails
    // too (see Maps).
    //
    void
    convert_user_zones ()
    {
      lock_guard<mutex> l (user_mutex);

      plan p;
      plan_user_drops (p);
      plan_user_maps (p);

      if (p.empty ())
        return;

      // Remove what's to be removed, and keep the conversions aside for
      // spawn() to run together, the same as execute() does. Note that we
      // only log a copy that we cannot remove, since the next start plans to
      // remove it again.
      //
      vector<const step*> ss;

      for (const step& s: p)
      {
        if (s.act == action::convert)
        {
          ss.push_back (&s);
          continue;
        }

        log ("{} \"{}\"", info (s.act).doing, s.from.generic_string ());

        if (error_code ec; !fs::remove (s.from, ec) && ec)
          log ("could not remove \"{}\": {}",
               s.from.generic_string (), ec.message ());
      }

      log ("converting user maps: {} steps, {} of them conversions",
           p.size (), ss.size ());

      if (ss.empty ())
        return;

      window_progress pg ("IW4x - Converting user maps", ss.size ());

      if (const vector<failure> f (spawn (ss, pg, severity::recoverable));
          !f.empty ())
        log ("{} of {} user map fastfiles could not be converted",
             f.size (), ss.size ());
    }
  }

  void
  convert ()
  {
    // Build a phase immediately before running it. This matters since
    // the phase before it may have moved things around and the next
    // planner should see that new state.
    //
    for (const phase_type& ph: phases)
    {
      plan p;
      ph.make (p);

      if (p.empty ())
        continue;

      // Conversion is represented by the missing apply function, so use
      // the same test here. Apart from being consistent with execute(),
      // we keeps ourself from having to know which action happens to
      // mean conversion.
      //
      size_t n (static_cast<size_t> (
                  ranges::count_if (p,
                                    [] (const step& s)
                                    {
                                      return info (s.act).apply == nullptr;
                                    })));

      log ("{}: {} steps, {} of them conversions", ph.name, p.size (), n);

      vector<failure> f;

      // There is no point flashing a window for a phase that just moves
      // a few files around. If there are conversions, though, they may
      // sit here for minutes and then some visible sign of life is
      // useful.
      //
      // The scope is intentional too. Suppose a conversion failed. We
      // want the progress window gone before fail() below shows the
      // result. If it stayed behind the message box, a full bar that no
      // longer moves would perhaps look like another part of the
      // conversion was still hung.
      //
      if (n == 0)
      {
        silent_progress pg;
        f = execute (p, pg);
      }
      else
      {
        window_progress pg ("IW4x - Converting fastfiles", n);
        f = execute (p, pg);
      }

      // Individual conversion failures don't stop the batch. Maybe the
      // next fastfile is perfectly fine and there is little reason to
      // throw that work away. So spawn() collects the fastfiles and we
      // report the lot here once every converter has had its chance.
      //
      if (!f.empty ())
      {
        // Note that a fastfile that failed to convert has no copy left (see
        // spawn()), so the next start tries it again whatever the revision
        // says.
        //
        record_revision ();

        vector<fs::path> damaged;
        vector<fs::path> failed;

        for (const failure& x: f)
          (x.damaged ? damaged : failed).push_back (x.from);

        auto names = [] (const vector<fs::path>& fs)
        {
          string r;

          for (const fs::path& s: fs)
            r.append (s.generic_string ()).append ("\n");

          return r;
        };

        // A damaged fastfile is down to the installation, so there is
        // nothing to report: the player has to repair it.
        //
        const string dm (
          damaged.empty ()
          ? string ()
          : format ("Your IW4x installation appears to be damaged: {} was unable "
                    "to read {} of its fastfiles:\n\n{}\n\n"
                    "This can happen when upgrading from a sufficiently old version "
                    "of IW4x. We suggest reinstalling IW4x into a clean directory.",
                    converter_name, damaged.size (), names (damaged)));

        if (failed.empty ())
          fail (dm);

        string m (format ("{} of {} fastfiles could not be converted:\n\n{}\n"
                          "See \"{}\" for what {} said about them.",
                          failed.size (), n, names (failed), log_file,
                          converter_name));

        if (!dm.empty ())
          m = dm + "\n\n" + m;

        // Offer to send the fastfiles along with the log, since we most
        // likely need the fastfile itself to tell what went wrong. Writing
        // the report may take a while with large fastfiles, so do it while
        // the player reads the message. Note that the reporter then shows up
        // on its own.
        //
        vector<fs::path> as {fs::path (log_file)};
        as.insert (as.end (), failed.begin (), failed.end ());

        jthread t (
          [o = Sentry::discover (),
           as = move (as),
           d = format ("{} of {} fastfiles could not be converted",
                       failed.size (), n)] ()
          {
            Sentry::offer (o, "zone_conversion", d, as);
          });

        fail (m, t);
      }
    }

    convert_user_zones ();

    record_revision ();
  }

  string
  search_path (string_view g)
  {
    // Internally the paths use generic separators, which is convenient
    // for constructing them. This string goes back to the game, though,
    // and it expects the usual Windows spelling. So construct it first
    // and fix the separators at the boundary.
    //
    // Note that this is a directory prefix, hence the trailing
    // separator.
    //
    string r (format ("{}/{}/", converted_root.generic_string (), g));
    ranges::replace (r, '/', '\\');

    return r;
  }
}

namespace Components
{
  std::string ZoneConvert::
  SearchPath (const std::string_view group)
  {
    return zone::search_path (group);
  }

  std::optional<std::string> ZoneConvert::
  UpdateUserZone (const std::filesystem::path& file)
  {
    return zone::update_user_zone (file);
  }

  std::optional<std::string> ZoneConvert::
  UserZoneSearchPath (const std::filesystem::path& file)
  {
    return zone::user_search_path (file);
  }

  ZoneConvert::
  ZoneConvert ()
  {
    Utils::NamedMutex m ("iw4x_zone_conversion");
    const lock_guard<Utils::NamedMutex> l (m);

    zone::convert ();
  }
}
