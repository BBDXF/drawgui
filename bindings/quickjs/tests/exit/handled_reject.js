try { await Promise.reject(new Error("handled")); } catch (e) { console.log("caught", e.message); }
