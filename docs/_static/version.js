/*
 * SPDX-FileCopyrightText: 2026 Vector Informatik GmbH
 *
 * SPDX-License-Identifier: MIT
 */

/*
 * Shows the SIL Kit version in the sidebar and in the window title, taken
 * from DOCUMENTATION_OPTIONS.VERSION (_static/documentation_options.js), so
 * the pages themselves don't change with every version.
 *
 * On https://vectorgrp.github.io/sil-kit-docs/ every version's folder has a
 * versions.json (written by the site builder of vectorgrp/sil-kit-docs):
 *
 *   {"current": "v5.0.9", "root": "../", "latest": "v5.0.9",
 *    "versions": [{"name": "v5.0.9", "path": "v5.0.9/"}, ...]}
 *
 * With it, the version becomes a drop-down that switches to the same page
 * in another version, and pages that aren't the latest release get a
 * banner. Without it (a release package, a local build), the version stays
 * plain text.
 */
(function () {
    'use strict';

    // This script lives in the docs' _static/ folder.
    const docsRoot = new URL('..', document.currentScript.src);
    const version = DOCUMENTATION_OPTIONS.VERSION;
    const pullRequests = 'https://github.com/vectorgrp/sil-kit/pull/';

    function isRelease(name) {
        return /^v\d+\.\d+\.\d+$/.test(name);
    }

    function pullRequestNumber(name) {
        const match = /^pr-(\d+)$/.exec(name);
        return match ? match[1] : null;
    }

    function label(name, data) {
        if (name === data.latest) {
            return name + ' (latest)';
        }
        if (name === 'main') {
            return name === data.current ? 'main (' + version + ', unreleased)' : 'main (unreleased)';
        }
        const number = pullRequestNumber(name);
        if (number !== null) {
            return 'PR #' + number + ' (preview)';
        }
        return name;
    }

    // The part of this page's address below the docs root, e.g.
    // "api/services/can.html#lifecycle".
    function pageWithinDocs() {
        const here = window.location.href;
        if (here.startsWith(docsRoot.href)) {
            return here.slice(docsRoot.href.length);
        }
        return '';
    }

    async function exists(url) {
        try {
            const response = await fetch(url, { method: 'HEAD' });
            return response.ok;
        } catch (error) {
            return false;
        }
    }

    // The same page in the other version if it has one, else its start page.
    async function switchTo(path, siteRoot) {
        const versionRoot = new URL(path, siteRoot);
        const samePage = new URL(pageWithinDocs(), versionRoot);
        const samePageWithoutAnchor = new URL(samePage.href);
        samePageWithoutAnchor.hash = '';
        if (await exists(samePageWithoutAnchor)) {
            window.location.href = samePage.href;
        } else {
            window.location.href = versionRoot.href;
        }
    }

    function dropDown(data, siteRoot) {
        const select = document.createElement('select');
        select.setAttribute('aria-label', 'Documentation version');

        const names = data.versions.map(function (entry) { return entry.name; });
        if (!names.includes(data.current)) {
            const option = document.createElement('option');
            option.value = '';
            option.textContent = label(data.current, data);
            select.appendChild(option);
        }
        for (const entry of data.versions) {
            const option = document.createElement('option');
            option.value = entry.path;
            option.textContent = label(entry.name, data);
            option.selected = entry.name === data.current;
            select.appendChild(option);
        }

        select.addEventListener('change', function () {
            if (select.value !== '') {
                switchTo(select.value, siteRoot);
            }
        });
        return select;
    }

    function banner(data, siteRoot) {
        if (data.current === data.latest) {
            return null;
        }
        const box = document.createElement('div');
        const title = document.createElement('p');
        const text = document.createElement('p');
        title.className = 'admonition-title';
        box.appendChild(title);
        box.appendChild(text);

        const number = pullRequestNumber(data.current);
        if (number !== null) {
            box.className = 'admonition note';
            title.textContent = 'Preview';
            const link = document.createElement('a');
            link.href = pullRequests + number;
            link.textContent = 'pull request #' + number;
            text.append('This is a preview of ', link, ', not a release.');
            return box;
        }

        if (data.current === 'main') {
            box.className = 'admonition note';
            title.textContent = 'Unreleased';
            text.append('This is the documentation of the main branch, not of a release.');
        } else if (isRelease(data.current)) {
            box.className = 'admonition warning';
            title.textContent = 'Older version';
            text.append('This is the documentation of SIL Kit ' + data.current + '.');
        } else {
            return null;
        }
        if (data.latest) {
            const latest = document.createElement('a');
            latest.href = siteRoot.href;
            latest.textContent = data.latest;
            text.append(' The latest release is ', latest, '.');
        }
        return box;
    }

    async function show() {
        const container = document.getElementById('silkit-version');
        if (!container) {
            return;
        }
        container.textContent = 'Version: ' + version;

        let data;
        try {
            const response = await fetch(new URL('versions.json', docsRoot));
            if (!response.ok) {
                return;
            }
            data = await response.json();
        } catch (error) {
            return;
        }
        const siteRoot = new URL(data.root, docsRoot);

        container.textContent = 'Version: ';
        container.appendChild(dropDown(data, siteRoot));

        const notice = banner(data, siteRoot);
        const body = document.querySelector('[itemprop="articleBody"]');
        if (notice && body) {
            body.prepend(notice);
        }
    }

    document.title = document.title.replace(/SIL Kit documentation$/, 'SIL Kit ' + version + ' documentation');

    if (document.readyState === 'loading') {
        document.addEventListener('DOMContentLoaded', show);
    } else {
        show();
    }
})();
