# Lock screen and login backgrounds

Ballpaper exports independent PNG images for lock screens and login greeters.
The exporter works without a running compositor, desktop shell or wallpaper
daemon. Noctalia and Umbriel are not required. The locker continues to own locking
and authentication; the display manager continues to own login sessions.

Open **Displays → Lock & Login**, then choose **Lock screen** or **Login
screen**. Each has its own saved consumer selection; neither is assumed or
inferred from your distribution. Select your application and follow its one-time
instructions. Noctalia Greeter offers separate **Edit greeter.toml** and
**Managed through NixOS** instructions; the native file is the default.

The enable button confirms that **you applied the configuration**. It does not
edit or verify another application's configuration. An exported image alone does
not connect a locker or greeter. Legacy enabled targets without a consumer
selection must be configured through this flow before further updates.

After enabling exports, finish setup with **Choose lock screen image…** or
**Choose login image…** on the same page. Enabling exports alone does not create
an image. The page shows when an image still needs to be selected.

You can also right-click a Library item → **Lock screen / login background…**
to change either image. Login image changes ask for confirmation because the
image appears before login for all users. Routine changes need no terminal command.
Desktop selections and rotations do not change either image.

Each target has its own **Disable image updates** button. Disabling prevents
future `set` requests, including Library selections and lock-screen portal
updates. It retains the last exported image and external configuration. To stop
displaying that image, select another background in the locker or greeter, or
undo the configuration copied during setup. Locking and login remain enabled.
The explicit CLI `export` command can still prepare a private image while updates
are disabled; it does not publish or refresh a consumer.

Still images retain their saved Ballpaper image adjustments. Videos and animated
images use a static poster frame. These exports do not reproduce desktop transition
effects or video playback. The consuming application controls display placement
and fit. Changing an image does not restart a locker, greeter, or desktop session.
Running consumers may cache an image until their next launch.

## Lock screen

The stable image is `$XDG_STATE_HOME/ballpaper/backgrounds/lockscreen.png`, or
`~/.local/state/ballpaper/backgrounds/lockscreen.png` with the default XDG paths.
Ballpaper atomically replaces this file after decoding the new image successfully.
Deleting or moving the original image does not break the lock screen.

```sh
# Print settings using the actual path for this account.
ballpaperctl backgrounds setup swaylock
# Or: hyprlock, noctalia

# Select the consumer and apply its printed settings first:
ballpaperctl backgrounds select lockscreen swaylock
ballpaperctl backgrounds enable lockscreen
ballpaperctl backgrounds set lockscreen /path/to/image.jpg
```

For swaylock, merge the generated `image=` line into the existing config. For
Hyprlock, set `path` in the existing background block, preserving authentication
widgets. For an unlisted locker, choose **Other locker** and use its documented
background-image setting.

### Noctalia lock screen

Select **Noctalia**, then **Copy setup commands**. With Noctalia running, review
and run those commands in your own terminal. They configure:

- `lockscreen.wallpaper` to Ballpaper's exported image path;
- `lockscreen.blurred_desktop = false`, so desktop capture does not replace it;
- Ballpaper's refresh command, so later image changes update Noctalia's cached
  wallpaper using a new, durable snapshot path.

The generated instructions include the actual XDG path for your account. They
are also available with `ballpaperctl backgrounds setup noctalia`. Ballpaper
prints these instructions; it does not silently edit Noctalia's configuration.
Complete them before enabling exports. If you already exported an image, select
it again after setup to apply it to the locker.

A blank lock-screen wallpaper after exporting usually means the consumer has
not been configured to read the exported file. For Noctalia, inspect it with:

```sh
noctalia msg config-get lockscreen.wallpaper
noctalia msg config-get lockscreen.blurred_desktop
```

The wallpaper must be a Ballpaper image path and desktop capture must be `false`.
An empty wallpaper value is not a connection to Ballpaper.

Other persistent lockers can use a refresh command through `ballpaperctl
backgrounds refresh-command EXECUTABLE ARG...`. A whole `{image}` argument becomes
the snapshot path; `{image:toml}` becomes that path quoted as a TOML string.
Arguments are passed directly, without a shell. Plain `export` never runs the
command. Failed refresh leaves the stable image unchanged; external side effects
cannot be rolled back. Snapshots are retained while consumers may reference them.

References: [swaylock](https://www.mankier.com/1/swaylock),
[Hyprlock](https://wiki.hypr.land/hypr-ecosystem/user/hyprlock/).

## Login greeter

The greeter needs a public image outside your home directory so it can read it
before login, including when homes are encrypted. Ballpaper shows your exact path:

```text
/var/lib/ballpaper/user-<your numeric UID>/greeter.png
```

Setup has two separate, one-time steps:

1. **Configure your chosen greeter.** Copy the displayed settings into the named
   configuration file, preserving login and authentication settings.
2. **Allow image updates.** Choose **Show one-time permission command**, review it,
   and run it in a terminal. `sudo` creates a dedicated image directory writable
   by your account and readable by the greeter. Ballpaper never launches
   authentication or handles passwords.

Then confirm the configuration and enable exports. If an image is already
prepared, choose **Apply prepared login image**. Future selections update the
public image directly and atomically, without running another administrator
command. The greeter displays it when it next loads its background; Ballpaper
never restarts a login session.

The setup helper has one fixed parent directory. It rejects unsafe ownership,
permissions, and symlinks before granting access to `user-<UID>` for the invoking
user. It does not grant write access to greeter configuration or install a
passwordless authorization rule. Existing images at the legacy
`/var/lib/ballpaper/greeter.png` are retained; update your consumer to the new,
account-specific path when migrating from the per-image command flow.

| Consumer | Where to apply the displayed settings |
| --- | --- |
| ReGreet | `/etc/greetd/regreet.toml`, or the file passed with `--config` |
| SDDM | The active theme's `theme.conf.user`, if it supports the `background` key |
| Noctalia Greeter | `/var/lib/noctalia-greeter/greeter.toml` |
| Noctalia Greeter managed by NixOS | Explicitly select **Managed through NixOS**, merge the module snippet, and apply it at the next planned reboot |
| Other greeters | The documented image-path setting for that greeter |

Changing the login image affects everyone who uses that configured greeter.
The exported image is publicly readable; only images you select are exported.
The helper's legacy `--publish IMAGE.png` command remains available for explicit
one-off administrator publication, but Ballpaper no longer uses it for routine
changes.

CLI setup follows the same model:

```sh
ballpaperctl backgrounds select greeter regreet
ballpaperctl backgrounds setup regreet
# Apply those settings and confirm them:
ballpaperctl backgrounds enable greeter
ballpaperctl backgrounds set greeter /path/to/image.jpg
# If permissions are missing, review and run the returned one-time --setup command.
# Run set again to publish the prepared image. Later set calls publish directly.
```

References: [ReGreet configuration](https://github.com/rharish101/ReGreet/blob/main/regreet.sample.toml),
[SDDM theme overrides](https://github.com/sddm/sddm/wiki/Theming),
[Noctalia Greeter configuration](https://docs.noctalia.dev/greeter/configuration/).

## Export, status and portal requests

```sh
ballpaperctl backgrounds status
ballpaperctl backgrounds export greeter /path/to/video.mp4
ballpaperctl backgrounds disable lockscreen
```

`export` creates the private PNG without publishing, requiring administrator
access, or requiring the target to be enabled. It reports `published: false`.
Use this to prepare an image or integrate another application. `set greeter`
returns `published: true` when it updates the public image. Before permissions
are set up, it returns `published: false`, `exported_image`, and a shell-quoted
one-time setup `command`; `set lockscreen` replaces the configured locker's image.

The Ballpaper XDG portal backend accepts `lockscreen` and `both` once the lock
screen target is enabled. It validates and prepares the lock image before changing
the desktop. Disabled targets, invalid images and cancelled confirmation dialogs
leave both unchanged. A combined request applies the desktop before publishing
the prepared lock image; it is not a cross-process atomic transaction. Runtime
failures return a portal error. Portal images do not inherit saved Ballpaper image
adjustments. Greeter backgrounds are a separate action because the XDG Wallpaper
portal does not define a greeter target.

Exports are explicit selections; they do not automatically follow desktop
rotations. No changes to other lockers or greeters are inferred from installed
packages. Actual consumer configuration is necessary before enabling a target.
