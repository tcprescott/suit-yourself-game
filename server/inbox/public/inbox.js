// Signs in and out.
import { ask, say } from "./page.js";
import * as reports from "./reports.js";

const [form, main, out] = ["sign-in", "main", "sign-out"].map((id) => document.getElementById(id));

function signedOut() {
  main.replaceChildren();
  out.hidden = true;
  form.hidden = false;
  document.getElementById("password").focus();
}

async function show() {
  await reports.show(main);
  form.hidden = true;
  out.hidden = false;
}

document.addEventListener("signed-out", signedOut);
form.addEventListener("submit", async (event) => {
  event.preventDefault();
  const password = document.getElementById("password");
  try {
    await ask("sign-in", { password: password.value });
    password.value = "";
    say("");
    await show();
  } catch (error) {
    say(error.message);
  }
});
out.addEventListener("click", async () => {
  await ask("sign-out", {}).catch(() => undefined);
  signedOut();
});
show().catch((error) => {
  if (form.hidden) say(error.message);
});
