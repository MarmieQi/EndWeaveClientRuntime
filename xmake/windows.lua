-- SPDX-FileCopyrightText: 2026 MarmieQi
-- SPDX-License-Identifier: Apache-2.0

import("core.base.json")
import("core.project.depend")
import("net.http")

local function fetch(url, name)
    local file = path.join("build/cache/windows", name)
    if not os.isfile(file) then
        os.mkdir(path.directory(file))
        http.download(url, file .. ".part")
        os.mv(file .. ".part", file)
    end
    return file
end

local function official_wheel()
    local release = json.decode(os.iorunv("curl.exe", {"-fsSL",
        "https://api.github.com/repos/EndstoneMC/endweave/releases/latest"}):trim())
    for _, asset in ipairs(release.assets) do
        if asset.name:match("^endstone_endweave%-.*%-abi3%-win_amd64%.whl$") then
            return fetch(asset.browser_download_url, asset.name)
        end
    end
    raise("No Windows ABI3 wheel in %s", release.tag_name)
end

function main(target)
    local mod = target:dep("EndWeaveClientRuntime")
    local embed = target:dep("ew_embed")
    local binding = target:dep("_python")
    local root = path.join("bin/windows", mod:name())
    local runtime = path.join(root, "runtime")
    local site = path.join(runtime, "site-packages")
    local archive = "bin/EndWeaveClientRuntime-win-x64.zip"
    local packages = path.join("build/windows", "packages", get_config("python_version"))
    local files = table.join({"xmake.lua", "xmake/windows.lua", "requirements.txt",
        mod:targetfile(), embed:targetfile(), binding:targetfile()}, os.files("python/**.py"))
    local notices = {"LICENSE", "NOTICE", "THIRD_PARTY_NOTICES.md"}
    local manifest = "licenses/manifest.txt"
    for file in io.lines(manifest) do
        if file:startswith("common/") or file:startswith("windows/") then
            table.insert(notices, "licenses/" .. file)
        end
    end
    local missing = false
    for _, file in ipairs(notices) do
        assert(os.isfile(file) and os.filesize(file) > 0, "Missing attribution: " .. file)
        if not os.isfile(path.join(root, file)) then missing = true end
    end
    files = table.join(files, notices, {manifest})
    local wheel = get_config("wheel")
    if wheel == "" then wheel = nil else table.insert(files, wheel) end

    local version = os.iorunv("python", {"--version"}):match("Python (%d+%.%d+%.%d+)")
    depend.on_changed(function ()
        assert(version:startswith(get_config("python_version") .. "."), "Use the configured Python major.minor on PATH")
        local zip = fetch("https://www.python.org/ftp/python/" .. version .. "/python-" .. version .. "-embed-amd64.zip",
                          "python-" .. version .. "-embed-amd64.zip")
        wheel = wheel or official_wheel()
        assert(path.filename(wheel):match("^endstone_endweave%-.*%-win_amd64%.whl$"), "Expected an EndWeave Windows wheel")
        depend.on_changed(function ()
            os.tryrm(packages)
            os.vrunv("python", {"-m", "pip", "install", "--no-compile", "--disable-pip-version-check",
                                "--quiet", "--target", packages, "-r", "requirements.txt"})
        end, {dependfile = target:dependfile(packages), files = {"requirements.txt"},
              values = {version}, changed = not os.isdir(packages)})
        os.tryrm(runtime)
        os.mkdir(runtime)
        os.vrunv("tar.exe", {"-xf", zip, "-C", runtime, "--exclude=*.exe", "--exclude=*._pth"})
        assert(os.isfile(path.join(runtime, "LICENSE.txt")), "Missing Python license")
        os.cp(packages, site)
        os.tryrm(path.join(site, "bin"))
        for _, source in ipairs(os.files("python/**.py")) do
            local dest = path.join(site, path.relative(source, "python"))
            os.mkdir(path.directory(dest))
            os.cp(source, dest)
        end
        os.mkdir(path.join(runtime, "native"))
        os.cp(mod:targetfile(), root .. "/")
        os.cp(embed:targetfile(), runtime .. "/")
        os.cp(binding:targetfile(), path.join(runtime, "native") .. "/")
        os.mkdir(path.join(root, "plugins"))
        local installed = path.join(root, "plugins", path.filename(wheel))
        if path.absolute(wheel) ~= path.absolute(installed) then os.cp(wheel, installed) end
        for _, old in ipairs(os.files(path.join(root, "plugins/endstone_endweave-*.whl"))) do
            if path.filename(old) ~= path.filename(wheel) then os.rm(old) end
        end
        for _, file in ipairs(notices) do
            local dest = path.join(root, file)
            os.mkdir(path.directory(dest))
            os.cp(file, dest)
        end
        json.savefile(path.join(root, "manifest.json"), {name = mod:name(), entry = mod:filename(),
                      version = mod:version(), type = "native", author = "MarmieQi"})
        os.vrunv("tar.exe", table.join({"-a", "-cf", archive, "-C", root, "manifest.json", mod:filename(), "runtime", "plugins/" .. path.filename(wheel)}, notices))
    end, {dependfile = target:dependfile(archive), files = files, values = {version, get_config("mode")},
          changed = missing or target:is_rebuilt() or not os.isfile(archive) or not os.isfile(path.join(root, "manifest.json"))})
end
