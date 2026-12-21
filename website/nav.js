(() => {
  const topbar = document.querySelector(".topbar");
  if (topbar) {
    let lastY = window.scrollY;
    let ticking = false;

    const updateTopbar = () => {
      const y = window.scrollY;
      if (y <= 60) {
        topbar.classList.remove("topbar--hidden");
      } else if (y > lastY + 6) {
        topbar.classList.add("topbar--hidden");
      } else if (y < lastY - 6) {
        topbar.classList.remove("topbar--hidden");
      }
      lastY = y;
      ticking = false;
    };

    window.addEventListener("scroll", () => {
      if (!ticking) {
        window.requestAnimationFrame(updateTopbar);
        ticking = true;
      }
    }, { passive: true });
  }

  const toast = document.getElementById("docs-toast");
  if (toast) {
    document.querySelectorAll("[data-docs-trigger]").forEach((el) => {
      el.addEventListener("click", (e) => {
        e.preventDefault();
        toast.textContent = "DOCS ARE COMING SOON \u2014 PROJECT W.M.D IS IN DEVELOPMENT";
        toast.classList.add("show");
        clearTimeout(window.__wmdToastTimer);
        window.__wmdToastTimer = setTimeout(() => toast.classList.remove("show"), 2600);
      });
    });
  }
})();
