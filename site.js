const viewer = document.querySelector(".viewer");
const viewerImage = viewer.querySelector("img");
const viewerLabel = document.querySelector("#viewer-label");
const viewerOriginal = viewer.querySelector(".viewer-original");

if (typeof viewer.showModal === "function") {
  let opener;
  document.addEventListener("click", (event) => {
    const link = event.target.closest("a[data-screen]");
    if (!link || event.defaultPrevented || event.button !== 0 ||
        event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;

    event.preventDefault();
    opener = link;
    viewerLabel.textContent = link.querySelector("img").alt;
    viewerImage.src = link.href;
    viewerOriginal.href = link.href.replace("/screens-web/", "/screens/");
    viewer.showModal();
  });

  viewer.addEventListener("click", (event) => {
    if (event.target !== viewer) return;
    const rect = viewer.getBoundingClientRect();
    if (event.clientX < rect.left || event.clientX > rect.right ||
        event.clientY < rect.top || event.clientY > rect.bottom) viewer.close();
  });

  viewer.addEventListener("close", () => opener?.focus({ preventScroll: true }));
}

const chapterLinks = [...document.querySelectorAll(".manual-nav a")];
function markChapter() {
  const target = ["#wifi", "#hotspot"].includes(location.hash) ? "#radio" : location.hash;
  for (const link of chapterLinks) {
    if (link.hash === target) link.setAttribute("aria-current", "location");
    else link.removeAttribute("aria-current");
  }
}
window.addEventListener("hashchange", markChapter);
markChapter();

const emulatorFrame = document.querySelector("#emulator-frame");
if (location.protocol === "file:") {
  document.querySelector("#local-help").hidden = false;
  document.querySelector(".emulator-link").hidden = true;
} else {
  const panel = document.createElement("iframe");
  panel.title = document.documentElement.lang === "es" ? "Emulador interactivo de Radio To Drone" : "Interactive Radio To Drone emulator";
  panel.src = document.documentElement.lang === "es" ? "emulator/?embedded&lang=es&v=1.2.1" : "emulator/?embedded&v=1.2.1";
  panel.loading = "lazy";
  panel.addEventListener("load", () => {
    const page = panel.contentDocument;
    if (!page) return;

    const resize = () => {
      const styles = page.defaultView.getComputedStyle(page.body);
      panel.style.height = `${Math.ceil(page.querySelector("main").getBoundingClientRect().bottom + parseFloat(styles.paddingBottom))}px`;
    };
    new ResizeObserver(resize).observe(page.querySelector("main") || page.body);
    resize();
  });
  emulatorFrame.append(panel);
}

const { githubUrl, demoVideoUrl, installerUrl, firmwareUrl, releaseStatus } = window.radioToDroneSite;
for (const [id, url] of [["release-install", installerUrl], ["release-download", firmwareUrl]]) {
  if (!url) continue;
  const link = document.getElementById(id);
  link.href = url;
  link.hidden = false;
}
if (installerUrl || firmwareUrl) {
  if (document.documentElement.lang !== "es") document.querySelector("#release-status").textContent = releaseStatus || "Radio To Drone 1.0 is available for the M-VAVE FM-1.";
}
if (githubUrl) {
  for (const placeholder of document.querySelectorAll("[data-github]")) {
    const link = document.createElement("a");
    link.className = placeholder.className;
    if (link.classList.contains("pending-link")) link.classList.replace("pending-link", "secondary");
    link.href = githubUrl;
    link.textContent = "GitHub";
    placeholder.replaceWith(link);
  }
}
if (demoVideoUrl) {
  const figure = document.querySelector("#demo-media");
  const poster = figure.querySelector("img");
  const video = document.createElement("video");
  video.src = demoVideoUrl;
  video.poster = poster.src;
  video.preload = "metadata";
  video.controls = true;
  video.playsInline = true;
  video.setAttribute("aria-label", document.documentElement.lang === "es" ? "Demostración de Radio To Drone en el dispositivo" : "Radio To Drone 1.0 launch trailer");
  poster.replaceWith(video);
  figure.querySelector("figcaption").textContent = document.documentElement.lang === "es" ? "Demostración de Radio To Drone en el dispositivo" : "Radio To Drone 1.0 launch trailer";
  document.querySelector("#demo-availability").hidden = true;
}

// Keep the reader at the same section when changing languages.
const languageSwitch = document.querySelector('.language-switch');
if (languageSwitch) languageSwitch.addEventListener('click', () => {
  languageSwitch.hash = location.hash;
});
