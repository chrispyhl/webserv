# webserv

A non-blocking HTTP/1.0 server written in C++17, inspired by NGINX. Team project at [42 Heilbronn](https://www.42heilbronn.de).

> **Status:** in progress

## Work in this repository

This is a two-person project with a clear split of responsibilities:

| Area | Owner | Branch |
|---|---|---|
| Configuration file parser | [craabe](https://github.com/gr1es) | [`craabe`](../../tree/craabe) |
| Socket layer and `poll()` event loop | [cpohl](https://github.com/chrispyhl) | [`cpohl`](../../tree/cpohl) |


## webserv: `craabe` branch

One half of webserv: config parser, routing, response building.

> **Heavily WIP.** Terminal output currently shows debug/testing output, not the final behavior.

### Build and run

```sh
make        # build
make run    # build and start
```

### Design choices

NGINX serves as reference with deliberate deviations.

**1) Token length limit**
- not emulated: NGINX limits config tokens to 4096 bytes
- this is a technical limitation, not a logic choice; no reason to fake it

**2) `\0` handling**
- not emulated: NGINX's tokenizer accepts `\0` mid-file, which breaks its logic later on
- no reason to emulate this lack of handling

**3) Default port**
- not emulated: without `listen`, NGINX defaults to `:80` (root) or `:8000`
- subject: 'config defines the ports'; so: no `listen` = config error
- also not emulated: NGINX lets `listen 127.0.0.1` default to `port 80`
- webserv throws an error instead

**4) `error_page` / `index` inheritance**
- emulated: a location defining its own `error_page`/`index` does not inherit the server's

```NGINX
server {
    error_page 404 /errors/404.html;
    error_page 500 /errors/500.html;
    location /upload {
        error_page 413 /errors/too_big.html;
    }
}
```
- `/upload` has 413, but NOT 404 or 500

**5) Allowed methods**
- webserv: GET is the only default -> upload/delete (POST/DELETE) need explicit `allow_methods`
- not emulated: NGINX's `limit_except` (inverted logic, needs a block with `deny all`); webserv uses a plain list: `allow_methods GET POST;`

**6) Virtual hosts**
- supported, although only optional per subject ('if you plan to implement virtual hosts'; little extra work)
- several hostnames on one IP/port (`localhost`, `api.localhost` -> `127.0.0.1`)
- server block is picked via the `Host` header
- no match or no `Host` -> first server defined for that IP/port

**7) Location matching**
- not emulated: NGINX matches prefixes character by character -> `location /files` also catches `/filesystem/a.txt`
- webserv requires whole path segments to match

**8) Regex**
- not supported, as not required by subject ('no regex required here')
- regex expressions are accepted as plain text wherever possible (`server_name ~^www\.` is stored as a plain name)
- regex location modifiers (`~`, `~*`) and `^~` (only meaningful alongside regex locations) throw: 'location modifiers are not supported'

**9) Gaps in listen addresses**
- not emulated: NGINX resolves an empty octet to 0 (`127..0.1` -> `127.0.0.1`), which is non-standard
- same goes for NGINX's behavior with missing octets (`12.0.1` becomes `12.0.0.1` as per old IPv4 standard)
- webserv throws

**10) Multiple `listen` arguments**
- are not supported -> one `listen` = one `address:port` or `port`
- anything else throws

**11) `client_max_body_size`**
- not emulated: NGINX's signed 64-bit limit (`off_t`)
- webserv accepts values up to `std::size_t`'s limit
- emulated: `client_max_body_size 0` (also `0k`, `0m`, `0g`) disables the limit, as in NGINX; webserv stores it as the upper limit of `std::size_t`

**12) `error_page` `=code`**
- not emulated: `error_page 404 =200 /example.html` would show the client a 200, hiding the actual error
- actual error codes are useful, especially during evaluation -> `=` argument throws

**13) IPv4**
- not emulated: support for `[::]:8080`
- not required by subject, not necessary for interfacing with browser/curl (default fallback to IPv4 if IPv6 doesn't answer)

**14) conf file `http { }` wrapper**
- not emulated: NGINX's `http {}` wrapper for the server directives
- webserv accepts only server directives at top level
- NOTE: NGINX BEHAVIOR MIGHT BE IMPLEMENTED LATER DOWN THE LINE

**15) return arguments**
- all NGINX forms are handled:
  - only code: `return 404`
  - redirect: `return 301 /new`
  - response body instead of redirect: `return 404 "not here"`
  - URL alone with standard code 302: `return http://42.com`

**16) no return variables**
- webserv does not emulate NGINX's handling of variables (out of project scope)
- --> variable arguments are taken literally or rejected, depending on context
  - `return 301 https://$host$request_uri` redirects to the literal text `https://$host$request_uri`
  - `return $scheme://42.com` throws ('invalid return code')

**17) server level return**
- `return` is allowed in the server block and applies before any location is chosen
- this is supported beyond the subject to emulate NGINX behavior

**18) hostname as listen address host**
- not emulated: NGINX accepts every hostname it can resolve as listen address
- webserv accepts IPv4-addresses (X.X.X.X) and specifically 'localhost' (regardless of lower-/upper-casing)
- NOTE: NGINX BEHAVIOR MIGHT BE IMPLEMENTED LATER DOWN THE LINE

**19) location syntax**
- emulated: `location = /path` (exact match: only `/path` itself, not `/path/sub`)
- not emulated: nested locations: not explicitly required by subject, (apparently) not part of the given tester executables (NOTE: MIGHT BE IMPLEMENTED LATER)
- not emulated: named locations (`location @name`); they are only reachable via `try_files`, which is not required by the subject -> throws 'location modifiers are not supported'
- not emulated: NGINX accepts paths without a leading `/` (`location a`), although they can never match a request -> webserv throws
- trailing slashes are normalized while parsing (`/files/` -> `/files`, except for `/`)
  - consequence: `location /a` and `location /a/` are duplicates in webserv, while NGINX treats them as two different locations

**20) error_page redirects**
- not emulated: `error_page 404 500` --> `500` as URI, which requires redirection
- webserv simply throws if URI does not start with `/`

**21) directives without NGINX equivalent**
- `upload_dir` and `cgi` are webserv's own directives; NGINX doesn't have those
- `cgi EXTENSION [interpreter path]`: with an interpreter, the script is run by it; without, the script is executed directly
  - interpreter path must be absolute (starts with `/`), otherwise webserv throws
  - missing or unusable interpreter (not found, not a file, not executable) only gives a warning; webserv still starts
  - reason: a missing interpreter on another machine (e.g. no `php-cgi`) shouldn't take down the whole server, only the affected scripts (502)

**22) `root` (mixed root rule)**
- partially emulated: subject and NGINX disagree on `root`
- location with its own `root`: the location prefix is replaced (subject)
  - `location /kapouet { root /tmp/www; }`: `/kapouet/pouic/toto/pouet` -> `/tmp/www/pouic/toto/pouet`
- root inherited from the server: the full request path is appended (NGINX)
  - `server { root ./www/main; location /files {} }`: `/files/a.txt` -> `./www/main/files/a.txt`
- reason: always replacing would drop inheriting locations' files into one shared folder (`/files/a.txt` -> `./www/main/a.txt`)

**23) response header names**
- not emulated: NGINX sends capitalized header names (`Content-Type`)
- webserv sends all header names in lowercase (`content-type`)
- HTTP treats header names as case-insensitive, so both are valid
- reason: header names are stored in lowercase, so the same header can't end up twice under different spellings (`Content-Type` + `content-type` are duplicates for webserv)

**24) `index` file names**
- not emulated: NGINX treats `index /index.html` as a path from the site's top folder; webserv throws
- not emulated: NGINX accepts `..` that leads out of the root folder (`index ../secret.html`); webserv throws
- `..` that stays inside is fine (`index sub/../index.html`)
- reason: mainly a guard against typos; the config is written by the server's admin, not by clients, so nobody is expected to escape the root folder on purpose
  - a leading `/` would make the index an absolute path on the machine (`/index.html` in the machine's root instead of the site's)

**25) return answers**
- a) not emulated: NGINX turns a redirect target like `/new-page` into a full address (`http://localhost:8080/new-page`) in the `location` header
  - webserv sends the target as written
  - reason: current HTTP allows addresses starting at `/`; browsers complete them themselves; NGINX behaves differently for legacy reasons which don't need emulating here
- b) not emulated: NGINX sends text answers (`return 200 "OK"`) with its `default_type`, usually `application/octet-stream` (browser downloads the text)
  - webserv always sends `text/plain`
  - reason: browsers display it in tab; makes it easier to just display messages for testing (normal use case) instead of having to download text files
- c) not emulated: NGINX's special code 444 (close the connection without any answer)
  - webserv treats 444 like any other code and sends its default page
  - NOTE: NGINX BEHAVIOR MIGHT BE IMPLEMENTED LATER DOWN THE LINE

**26) `DELETE` handling**
- not emulated: NGINX allows `DELETE` methods directed at directories if the Request path ends in `/`; deletes folder and everything inside, regardless of individual file permissions
- webserv: forbids `DELETE` on all directories with error Response "403 Forbidden"
- reasoning:
  - pragmatic reason: subject only asks for *file* deletion
  - design reason: avoid unintentional wholesale file deletion, which can be dangerous as it would even delete read-only files inside `DELETE`d folder!
  - lazy reason: Request path ending `/` get trimmed before even reaching `route_request()`

**27) `POST` handling**
- Request path provides name for file that is to be uploaded? use that filename on server disk
- no file name in Request path? webserv generates name for file
  - format: `upload_YEAR-MONTH-DAY_HOUR:MINUTE:SECOND` + extension, if extension is known to webserv, taken from `content-type` header
  - `_0`, `_1`, ... numbering is inserted before the extension if a file with that name exists upon generation (might happen if several `POST` Requests arrive in the same second)
- not emulated: NGINX's WebDAV module overwrites existing files (resulting in `204` "No Content")
  - webserv creates the file with a numeric affix before the extension
  - so "example.txt" becomes "example_1.txt" on disk IF "example.txt" and "example_0.txt" already exist
  - reason: uploads come from anonymous visitors; two people's `portrait.jpg` shouldn't replace each other --> better safe than sorry, since a numeric affix can be cleaned up, but an overwritten file is gone for good
- new file uploaded: Response code `201` ("Created") (behavior of NGINX's module "WebDAV"'s `PUT` method [NGINX itself has no `POST` uploads])
- `POST` Requests can't create new folders in the upload directory: either the parent folders for the file exist or it gets Response code `404` "Not Found"
  - a raw `POST` whose path names an existing folder results in `403` "Forbidden"; exception: the location's own path (`POST /upload`), where a file name is generated instead
- a non-script `POST` Request targeting a location without an `upload_dir` configured in the .conf file results in Response code `405` "Method Not Allowed"; `allow` header in this Response leaves out `POST` in this case


**28) addresses in the config are not verified**
- emulated: NGINX takes `return` targets and `error_page` addresses from config exactly as written without checking or encoding their characters (for example, umlauts might cause trouble)
- webserv is slightly more helpful in guarding against faulty configs and checks the basic shape (`error_page` address starts with `/`, a lone `return` target starts with `http://` or `https://`)
- reason for not guarding further: the config is written by the admin, who writes these values as addresses on purpose; a mistake only breaks their own redirect or error page, not the server
  - names coming from visitors (upload file names) are a different case: webserv encodes those itself before putting them into the `location` header or a HTML link
