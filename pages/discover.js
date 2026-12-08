"use strict";
const el = id => document.getElementById(id);
let page = 0, pageCount = 1, generation = 0;
const initial = new URLSearchParams(location.search);
el("author").value = initial.get("author") || "";
el("query").value = initial.get("q") || "";
async function json(url) {
    const response = await fetch(url);
    const data = await response.json();
    if (!response.ok) throw new Error(data.error?.message || "Request failed.");
    return data;
}
async function load() {
    const request = ++generation;
    const author = el("author").value.trim();
    const params = new URLSearchParams({q: el("query").value.trim(), author,
        filter: el("difficulty").value, page: String(page), page_size: "10"});
    el("prev").disabled = el("next").disabled = true;
    el("results").replaceChildren();
    el("profileTitle").textContent = author ? "Creator: " + author : "Creator profile";
    el("profileStats").textContent = author ? "Loading profile..." : "Choose a creator to view public statistics.";
    el("status").textContent = "Loading levels...";
    const profileRequest = author ? json("/api/profiles/" + encodeURIComponent(author)).then(profile => {
        if (request !== generation) return;
        el("profileTitle").textContent = profile.username;
        el("profileStats").textContent = profile.level_count + " published levels · " + profile.downloads +
            " downloads · +" + profile.likes + " / -" + profile.dislikes;
    }).catch(error => { if (request === generation) el("profileStats").textContent = error.message; }) : Promise.resolve();
    try {
        const result = await json("/api/discover?" + params);
        if (request !== generation) return;
        page = result.page; pageCount = result.page_count;
        for (const level of Object.values(result.levels)) {
            const item = document.createElement("li"), link = document.createElement("a");
            item.textContent = level.name + " (" + level.level_id + ") — ";
            link.textContent = level.owner;
            link.href = "/discover?author=" + encodeURIComponent(level.owner);
            item.append(link, document.createTextNode(" · " + level.downloads + " downloads · +" + level.likes + " / -" + level.dislikes +
                " · difficulty " + (level.difficulty ?? "unrated") + " · build " + level.api_version_id));
            if (typeof level.download_url === "string" && /^\/downloads\/[a-f0-9]{32}$/.test(level.download_url)) {
                const download = document.createElement("a");
                download.href = level.download_url;
                download.textContent = "Download";
                item.append(document.createTextNode(" · "), download);
            }
            el("results").append(item);
        }
        el("status").textContent = result.total + " results · page " + (page + 1) + "/" + pageCount;
        el("prev").disabled = page === 0;
        el("next").disabled = page + 1 >= pageCount;
    } catch (error) {
        if (request === generation) el("status").textContent = error.message;
    }
    await profileRequest;
}
el("searchForm").addEventListener("submit", event => { event.preventDefault(); page = 0; load(); });
el("prev").addEventListener("click", () => { if (page > 0) { --page; load(); } });
el("next").addEventListener("click", () => { if (page + 1 < pageCount) { ++page; load(); } });
load();
