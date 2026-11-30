import { createClient } from "@/lib/supabase/server";
import { NextResponse, type NextRequest } from "next/server";
import { safeNext } from "@/lib/safe-next";

// Google -> Supabase -> here with a PKCE code. The before-user-created hook has already refused
// anyone not on the list, and Supabase reports that as an error on this URL.
export async function GET(request: NextRequest) {
  const { searchParams, origin } = new URL(request.url);
  const code = searchParams.get("code");
  const next = safeNext(searchParams.get("next"));

  if (searchParams.get("error")) {
    const desc = searchParams.get("error_description") ?? "";
    const code = /not on the auselia lab list|403/i.test(desc) ? "not_allowed" : "generic";
    return NextResponse.redirect(`${origin}/login?error=${code}`);
  }
  if (code) {
    const supabase = await createClient();
    const { error } = await supabase.auth.exchangeCodeForSession(code);
    if (!error) return NextResponse.redirect(`${origin}${next}`);
  }
  return NextResponse.redirect(`${origin}/login?error=expired`);
}
