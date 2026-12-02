# SPDX-FileCopyrightText: 2023 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# Configuration file for the Sphinx documentation builder.
#
# This file only contains a selection of the most common options. For a full
# list see the documentation:
# http://www.sphinx-doc.org/en/master/config

# -- Path setup --------------------------------------------------------------

# If extensions (or modules to document with autodoc) are in another directory,
# add these directories to sys.path here. If the directory is relative to the
# documentation root, use os.path.abspath to make it absolute, like shown here.

import os
import shutil
import sys
import sphinx_rtd_theme

# The changelog of the unreleased version is assembled from one fragment file
# per change (docs/changelog/unreleased/), so that PRs don't conflict on it.
# This writes changelog/versions/latest.md and the version list included by
# changelog/overview.rst.
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'changelog'))
import assemble
changelog_latest_listed = assemble.write_docs_sources()

# -- Project information -----------------------------------------------------

project = 'SIL Kit'
copyright = '2022 Vector Informatik GmbH'
author = 'Vector Informatik GmbH'
version = '1.0.0'
# The full version, including alpha/beta/rc tags
release = version

###  The master toctree document. ###
# This is used mainly for the html_sidebars: globaltoc.html to show a
# static self-defined ToC at every page.
# ATTENTION: The main (entry) page is STILL the index.rst and therefore
# a layout.html template was added in _templates/ which extends 
# the navigation header line of the layout.html
master_doc = 'contents'

# -- General configuration ---------------------------------------------------

# Add any Sphinx extension module names here, as strings. They can be
# extensions coming with Sphinx (named 'sphinx.ext.*') or your custom
# ones.
extensions = [
    'sphinx_rtd_theme',
    'sphinx.ext.extlinks',
    'breathe',
    'myst_parser',
]

extlinks = {'repo-link': ('https://github.com/vectorgrp/sil-kit/tree/main/%s', '%s')}

# For automatic creation of labels per section
autosectionlabel_prefix_document = True
autosectionlabel_maxdepth = 10

# Additional flags to further configure Sphinx
numfig = True
numfig_secnum_depth = 1
numfig_format = {'figure': 'Figure %s'}

# Breathe Configuration
# The breathe project property is already set in the CMakeLists.txt
# breathe_projects = { "PROJECT_NAME": "PATH_TO_DOXYGEN_XML_FOLDER" }

breathe_default_project = "SilKit"

breathe_default_members = ('members', 'undoc-members')

# Add any paths that contain templates here, relative to this directory.
templates_path = ['_templates']

# List of patterns, relative to source directory, that match files and
# directories to ignore when looking for source files.
# This pattern also affects html_static_path and html_extra_path.
exclude_patterns = [
    '_build', 'Thumbs.db', '.DS_Store',
    'overview/overview.rst',
    'changelog/versions/template.md',
    'changelog/unreleased',
]
if not changelog_latest_listed:
    exclude_patterns.append('changelog/versions/latest.md')

# The name of the Pygments (syntax highlighting) style to use.
#pygments_style = 'sphinx'

# -- Options for HTML output -------------------------------------------------

# The theme to use for HTML and HTML Help pages.  See the documentation for
# a list of builtin themes.
#
html_theme = 'sphinx_rtd_theme'
#html_theme = 'bizstyle'

html_sidebars = {
   '**': ['globaltoc.html', 'sourcelink.html', 'searchbox.html'],
   'using/windows': ['windowssidebar.html', 'searchbox.html'],
}

html_theme_options = {
  'navigation_depth': 5
}

# Add any paths that contain custom static files (such as style sheets) here,
# relative to this directory. They are copied after the builtin static files,
# so a file named "default.css" will overwrite the builtin "default.css".
html_static_path = ['_static']

html_css_files = [
    'custom.css'
]

# Only the "View page source" link needs the copies of the sources; search
# reads the HTML pages.
html_copy_source = False


def remove_unused_theme_fonts(app, exception):
    """sphinx_rtd_theme ships fonts that browsers never load: its CSS doesn't
    reference _static/fonts/ at all, and next to the woff2 files in
    _static/css/fonts/, which every current browser picks, it lists woff,
    ttf, eot and svg as fallbacks."""
    if exception is not None or app.builder.format != 'html':
        return
    static_dir = os.path.join(app.outdir, '_static')
    shutil.rmtree(os.path.join(static_dir, 'fonts'), ignore_errors=True)
    css_fonts_dir = os.path.join(static_dir, 'css', 'fonts')
    if not os.path.isdir(css_fonts_dir):
        return
    for name in os.listdir(css_fonts_dir):
        if not name.endswith('.woff2'):
            os.remove(os.path.join(css_fonts_dir, name))


def setup(app):
    app.connect('build-finished', remove_unused_theme_fonts)

# -- Options for MyST --------------------------------------------------------

# See https://myst-parser.readthedocs.io/en/v0.15.1/syntax/optional.html
myst_enable_extensions = ['colon_fence']
