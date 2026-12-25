// Serves the firmware update manifests. Deploy with tools/publish_release.rb
// A plain object, so there is nothing to install.
export default {
  worker: {
    name: "lysn-controller-updates",
    compatibilityDate: "2026-12-24",
    domains: ["updates.controller.lysn.bar"],
    workersDev: false,
    previewUrls: false,
  },
};
